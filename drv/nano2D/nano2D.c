/****************************************************************************
*
*    Copyright 2012 - 2022 Vivante Corporation, Santa Clara, California.
*    All Rights Reserved.
*
*    Permission is hereby granted, free of charge, to any person obtaining
*    a copy of this software and associated documentation files (the
*    'Software'), to deal in the Software without restriction, including
*    without limitation the rights to use, copy, modify, merge, publish,
*    distribute, sub license, and/or sell copies of the Software, and to
*    permit persons to whom the Software is furnished to do so, subject
*    to the following conditions:
*
*    The above copyright notice and this permission notice (including the
*    next paragraph) shall be included in all copies or substantial
*    portions of the Software.
*
*    THE SOFTWARE IS PROVIDED 'AS IS', WITHOUT WARRANTY OF ANY KIND,
*    EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
*    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT.
*    IN NO EVENT SHALL VIVANTE AND/OR ITS SUPPLIERS BE LIABLE FOR ANY
*    CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
*    TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
*    SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
*
*****************************************************************************/

#include "nano2D.h"
#include "nano2D_user.h"
#include "series_common.h"

#define NUM_LINK_WORDS 2

#define SWAP(a, b) (a) ^= (b) ^= (a) ^= (b)

typedef enum n2d_rec_pos
{
    N2D_LEFT,
    N2D_RIGHT,
    N2D_LEFT_TOP,
    N2D_RIGHT_TOP,
    N2D_LEFT_BOTTOM,
    N2D_RIGHT_BOTTOM,
    N2D_CROSS,
    N2D_NONE,
}
n2d_rec_pos_t;

struct _gco2D
{
    n2d_uint32_t        coreCount;
    /* current core id */
    n2d_core_id_t       currentCoreId;

    n2d_user_hardware_t* hardware;
};
typedef struct _gco2D* gco2D;

struct _gcoDevice
{
    n2d_uint32_t        deviceCount;
    /* current device index */
    n2d_device_id_t     currentDeviceIndex;

    gco2D               engine[MAX_DEVICE];
};
typedef struct _gcoDevice* gcoDevice;

static gcoDevice  g_Device = N2D_NULL;
static gco2D      g_Engine = N2D_NULL;

static n2d_int32_t s_running = 0;

#define gcmGETHARDWARE(Hardware) \
{ \
    Hardware = &g_Engine->hardware[g_Engine->currentCoreId]; \
    N2D_ASSERT(Hardware != N2D_NULL); \
}

n2d_error_t gcCheckContext()
{
    return (s_running > 0) ? N2D_SUCCESS : N2D_NO_CONTEXT;
}

static n2d_point_t gcRotatePointSrc(
    n2d_int32_t width,
    n2d_int32_t height,
    n2d_orientation_t orientation,
    gcsSURF_INFO* Surface,
    n2d_point_t point)
{
    n2d_point_t ret;
    
    switch (orientation)
    {
        case N2D_90:
            ret.x = height - point.y;
            ret.y = point.x + Surface->alignedWidth - width;
            break;

        case N2D_180:
            ret.x = Surface->alignedWidth - point.x;
            ret.y = Surface->alignedHeight - point.y;
            break;

        case N2D_270:
            ret.x = point.y + Surface->alignedHeight - height;
            ret.y = width - point.x;
            break;

        case N2D_FLIP_X:
            ret.x = point.x + Surface->alignedWidth - width;
            ret.y = point.y;
            break;

        case N2D_FLIP_Y:
            ret.x = point.x;
            ret.y = point.y + Surface->alignedHeight - height;
            break;

        case N2D_0:
        default:
            ret = point;
            break;    
    }

    return ret;
}

static n2d_point_t gcRotatePoint(
    n2d_int32_t width,
    n2d_int32_t height,
    n2d_orientation_t orientation,
    n2d_point_t point)
{
    n2d_point_t ret;

    switch (orientation)
    {
    case N2D_90:
        ret.x = height - point.y;
        ret.y = point.x;
        break;

    case N2D_180:
        ret.x = width - point.x;
        ret.y = height - point.y;
        break;

    case N2D_270:
        ret.x = point.y;
        ret.y = width - point.x;
        break;

    case N2D_0:
    default:
        ret = point;
        break;
    }

    return ret;
}

static gcsRECT gcRotateRect(
    n2d_int32_t width,
    n2d_int32_t height,
    n2d_orientation_t orientation,
    gcsRECT rect,
    gcsSURF_INFO* Surface,
    n2d_bool_t isDst,
    n2d_int32_t* newwidth,
    n2d_int32_t* newheight
)
{
    gcsRECT ret;
    n2d_point_t pt1, pt2;
    n2d_int32_t n = 0;

    switch (orientation)
    {
    case N2D_270:
        pt1.x = rect.right;
        pt1.y = rect.top;
        pt2.x = rect.left;
        pt2.y = rect.bottom;
        n = 1;
        break;

    case N2D_180:
        pt1.x = rect.right;
        pt1.y = rect.bottom;
        pt2.x = rect.left;
        pt2.y = rect.top;
        break;

    case N2D_90:
        pt1.x = rect.left;
        pt1.y = rect.bottom;
        pt2.x = rect.right;
        pt2.y = rect.top;
        n = 1;
        break;

    case N2D_0:
    default:
        pt1.x = rect.left;
        pt1.y = rect.top;
        pt2.x = rect.right;
        pt2.y = rect.bottom;
        break;
    }

    if (isDst) 
    {
        pt1 = gcRotatePoint(width, height, orientation, pt1);
        pt2 = gcRotatePoint(width, height, orientation, pt2);
    }
    else 
    {
        pt1 = gcRotatePointSrc(width, height, orientation, Surface, pt1);
        pt2 = gcRotatePointSrc(width, height, orientation, Surface, pt2);
    }

    ret.left = pt1.x;
    ret.top = pt1.y;
    ret.right = pt2.x;
    ret.bottom = pt2.y;

    if (n == 1)
    {
        if (newwidth != N2D_NULL)
        {
            *newwidth = height;
        }

        if (newheight != N2D_NULL)
        {
            *newheight = width;
        }
    }

    return ret;
}

static n2d_error_t checkRectangle(
    n2d_buffer_t* buffer,
    n2d_rectangle_t* rect,
    n2d_rectangle_t* correctRect)
{
    n2d_int32_t width = buffer->width;
    n2d_int32_t height = buffer->height;

    if (buffer->orientation == N2D_90 || buffer->orientation == N2D_270) 
    {
        SWAP(width, height);
    }

    if (rect->x < 0 || rect->x > width || 
        rect->y < 0 || rect->y > height ||
        rect->width < 0 || rect->height < 0) 
    {
        return N2D_INVALID_ARGUMENT;
    }

    correctRect->x = rect->x;
    correctRect->y = rect->y;
    correctRect->width = rect->width;
    correctRect->height = rect->height;

    if (correctRect->x + correctRect->width > width) 
    {
        correctRect->width = width - correctRect->x;
    }
    if (correctRect->y + correctRect->height > height) 
    {
        correctRect->height = height - correctRect->y;
    }

    return N2D_SUCCESS;
}

static gcsRECT gcRectIntersect(
    gcsRECT rect1,
    gcsRECT rect2)
{
    gcsRECT rect;

    if ((rect1.right < rect2.left) || (rect2.right < rect1.left) ||
        (rect1.bottom < rect2.top) || (rect2.bottom < rect1.top))
    {
        rect.left = 0;
        rect.right = 0;
        rect.top = 0;
        rect.bottom = 0;
    }
    else
    {
        rect.left = N2D_MAX(rect1.left, rect2.left);
        rect.right = N2D_MIN(rect1.right, rect2.right);
        rect.top = N2D_MAX(rect1.top, rect2.top);
        rect.bottom = N2D_MIN(rect1.bottom, rect2.bottom);
    }

    return rect;
}

static n2d_bool_t gcRectSame(
    gcsRECT rect1,
    gcsRECT rect2)
{
    return (rect1.left == rect2.left) &&
        (rect1.right == rect2.right) &&
        (rect1.top == rect2.top) &&
        (rect1.bottom == rect2.bottom);
}

static void gcRect2gcsRECT(
    gcsRECT* dst,
    n2d_rectangle_t* src)
{
    dst->left = src->x;
    dst->top = src->y;
    dst->right = src->x + src->width;
    dst->bottom = src->y + src->height;
}

static void gcSrcRectAlign(
    n2d_int32_t width,
    n2d_int32_t height,
    n2d_orientation_t orientation,
    gcsSURF_INFO* Surface,
    n2d_rectangle_t* srcRect)
{
    switch (orientation)
    {
        case N2D_90:           
            srcRect->y = srcRect->y + Surface->alignedWidth - width;
            break;

        case N2D_180:
            srcRect->x = srcRect->x + Surface->alignedWidth - width;
            srcRect->y = srcRect->y + Surface->alignedHeight - height;
            break;

        case N2D_270:
            srcRect->x = srcRect->x + Surface->alignedHeight - height;
            break;

        case N2D_FLIP_X:
            srcRect->x = srcRect->x + Surface->alignedWidth - width;
            break;

        case N2D_FLIP_Y:
            srcRect->y = srcRect->y + Surface->alignedHeight - height;
            break;

        case N2D_0:
        default:
            break;    
    }
}

static n2d_error_t gcEnableAlphaBlend(
    IN n2d_user_hardware_t* Hardware,
    IN gceSURF_BLEND_FACTOR_MODE SrcFactorMode,
    IN gceSURF_BLEND_FACTOR_MODE DstFactorMode
)
{
    gcs2D_MULTI_SOURCE_PTR src = &Hardware->state.multiSrc[Hardware->state.currentSrcIndex];

    gcSetBlendState(Hardware,
        src->srcAlphaMode,
        src->dstAlphaMode,
        src->srcGlobalAlphaMode,
        src->dstGlobalAlphaMode,
        src->srcColorMode,
        src->dstColorMode
    );

    src->enableAlpha = N2D_TRUE;
    src->srcFactorMode = SrcFactorMode;
    src->dstFactorMode = DstFactorMode;
    /* Success. */
    return N2D_SUCCESS;
}

n2d_error_t gcSetAlphaBlend(
    n2d_buffer_format_t srcfmt,
    n2d_buffer_format_t dstfmt,
    n2d_blend_t blend)
{
    n2d_error_t error;
    n2d_bool_t src_color = N2D_TRUE;
    n2d_bool_t dst_color = N2D_TRUE;
    n2d_user_hardware_t* hardware = N2D_NULL;
    gcs2D_MULTI_SOURCE* src = N2D_NULL;
    gceSURF_BLEND_FACTOR_MODE srcFactor = gcvSURF_BLEND_ZERO;
    gceSURF_BLEND_FACTOR_MODE dstFactor = gcvSURF_BLEND_ZERO;

    gcmGETHARDWARE(hardware);

    src = &hardware->state.multiSrc[hardware->state.currentSrcIndex];

    if (blend == N2D_BLEND_NONE)
    {
        src->enableAlpha = N2D_FALSE;

        return N2D_SUCCESS;
    }

    switch (blend)
    {
    case N2D_BLEND_SRC_OVER:
        srcFactor = gcvSURF_BLEND_ONE;
        dstFactor = gcvSURF_BLEND_INVERSED;
        break;

    case N2D_BLEND_DST_OVER:
        srcFactor = gcvSURF_BLEND_INVERSED;
        dstFactor = gcvSURF_BLEND_ONE;
        break;

    case N2D_BLEND_SRC_IN:
        srcFactor = gcvSURF_BLEND_STRAIGHT;
        dstFactor = gcvSURF_BLEND_ZERO;
        dst_color = N2D_FALSE;
        break;

    case N2D_BLEND_DST_IN:
        srcFactor = gcvSURF_BLEND_ZERO;
        dstFactor = gcvSURF_BLEND_STRAIGHT;
        src_color = N2D_FALSE;
        break;

    case N2D_BLEND_ADDITIVE:
        srcFactor = gcvSURF_BLEND_ONE;
        dstFactor = gcvSURF_BLEND_ONE;
        break;

    case N2D_BLEND_SUBTRACT:
        srcFactor = gcvSURF_BLEND_ONE;
        dstFactor = gcvSURF_BLEND_INVERSED;
        src_color = N2D_FALSE;
        break;

    case N2D_BLEND_CLEAR:
        srcFactor = gcvSURF_BLEND_ZERO;
        dstFactor = gcvSURF_BLEND_ZERO;
        src_color = N2D_FALSE;
        dst_color = N2D_FALSE;
        break;

    case N2D_BLEND_SRC:
        srcFactor = gcvSURF_BLEND_ONE;
        dstFactor = gcvSURF_BLEND_ZERO;
        dst_color = N2D_FALSE;
        break;

    case N2D_BLEND_DST:
        srcFactor = gcvSURF_BLEND_ZERO;
        dstFactor = gcvSURF_BLEND_ONE;
        src_color = N2D_FALSE;
        break;

    case N2D_BLEND_SRC_OUT:
        srcFactor = gcvSURF_BLEND_INVERSED;
        dstFactor = gcvSURF_BLEND_ZERO;
        dst_color = N2D_FALSE;
        break;

    case N2D_BLEND_DST_OUT:
        srcFactor = gcvSURF_BLEND_ZERO;
        dstFactor = gcvSURF_BLEND_INVERSED;
        src_color = N2D_FALSE;
        break;

    case N2D_BLEND_SRC_ATOP:
        srcFactor = gcvSURF_BLEND_STRAIGHT;
        dstFactor = gcvSURF_BLEND_INVERSED;
        break;

    case N2D_BLEND_DST_ATOP:
        srcFactor = gcvSURF_BLEND_INVERSED;
        dstFactor = gcvSURF_BLEND_STRAIGHT;
        break;

    case N2D_BLEND_XOR:
        srcFactor = gcvSURF_BLEND_INVERSED;
        dstFactor = gcvSURF_BLEND_INVERSED;
        break;

    default:
        N2D_ON_ERROR(N2D_NOT_SUPPORTED);
        break;
    }

    /* Check the format. */
    if ((src_color && srcfmt == N2D_A8) || (dst_color && dstfmt == N2D_A8))
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    N2D_ON_ERROR(gcEnableAlphaBlend(hardware, srcFactor, dstFactor));

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

static void gcResetState(n2d_void)
{
    n2d_state_t* state = N2D_NULL;
    n2d_uint32_t srcGlobalColor, dstGlobalColor;
    gceSURF_PIXEL_ALPHA_MODE srcAlphaMode, dstAlphaMode;
    gceSURF_PIXEL_COLOR_MODE srcColorMode, dstColorMode;
    gceSURF_GLOBAL_ALPHA_MODE srcGlobalAlphaMode, dstGlobalAlphaMode;
    /*palette state*/
    n2d_uint32_t        paletteIndexCount;
    n2d_uint32_t        paletteFirstIndex;
    n2d_bool_t          paletteConvert;
    n2d_bool_t          paletteProgram;
    void* paletteTable;
    gcs2D_MULTI_SOURCE* currentSrc = N2D_NULL;
    n2d_user_hardware_t* hardware = N2D_NULL;

    gcmGETHARDWARE(hardware);

    state = &hardware->state;
    currentSrc = &state->multiSrc[state->currentSrcIndex];

    srcGlobalAlphaMode = currentSrc->srcGlobalAlphaMode;
    dstGlobalAlphaMode = currentSrc->dstGlobalAlphaMode;
    srcGlobalColor = currentSrc->srcGlobalColor;
    dstGlobalColor = currentSrc->dstGlobalColor;

    srcAlphaMode = currentSrc->srcAlphaMode;
    dstAlphaMode = currentSrc->dstAlphaMode;
    srcColorMode = currentSrc->srcColorMode;
    dstColorMode = currentSrc->srcColorMode;
    paletteIndexCount = state->paletteIndexCount;
    paletteFirstIndex = state->paletteFirstIndex;
    paletteConvert = state->paletteConvert;
    paletteProgram = state->paletteProgram;
    paletteTable = state->paletteTable;
    paletteConvert = state->paletteConvert;

    n2d_user_os_memory_fill(state, 0, sizeof(*state));

    currentSrc->srcGlobalAlphaMode = srcGlobalAlphaMode;
    currentSrc->dstGlobalAlphaMode = dstGlobalAlphaMode;
    currentSrc->srcGlobalColor = srcGlobalColor;
    currentSrc->dstGlobalColor = dstGlobalColor;

    currentSrc->srcAlphaMode = srcAlphaMode;
    currentSrc->dstAlphaMode = dstAlphaMode;
    currentSrc->srcColorMode = srcColorMode;
    currentSrc->srcColorMode = dstColorMode;

    state->paletteIndexCount = paletteIndexCount;
    state->paletteFirstIndex = paletteFirstIndex;
    state->paletteConvert = paletteConvert;
    state->paletteProgram = paletteProgram;
    state->paletteTable = paletteTable;
    state->paletteConvert = paletteConvert;
}

static n2d_error_t gcCheckSrcFormat(
    n2d_buffer_format_t format,
    n2d_bool_t* is_yuv)
{
    n2d_error_t error;
    n2d_bool_t yuv = N2D_FALSE;

    switch (format)
    {
    case N2D_RGBA8888:
    case N2D_RGBX8888:
    case N2D_RGB888:
    case N2D_RGB888_PLANAR:
    case N2D_R10G10B10A2:
    case N2D_R5G5B5A1:
    case N2D_R5G5B5X1:
    case N2D_RGBA4444:
    case N2D_RGBX4444:
    case N2D_RGB565:
    case N2D_BGRA8888:
    case N2D_BGRX8888:
    case N2D_B10G10R10A2:
    case N2D_B5G5R5A1:
    case N2D_B5G5R5X1:
    case N2D_BGRA4444:
    case N2D_BGRX4444:
    case N2D_BGR888:
    case N2D_BGR565:
    case N2D_ABGR8888:
    case N2D_XBGR8888:
    case N2D_A2B10G10R10:
    case N2D_A1B5G5R5:
    case N2D_X1B5G5R5:
    case N2D_ABGR4444:
    case N2D_XBGR4444:
    case N2D_ARGB8888:
    case N2D_XRGB8888:
    case N2D_A2R10G10B10:
    case N2D_A1R5G5B5:
    case N2D_X1R5G5B5:
    case N2D_ARGB4444:
    case N2D_XRGB4444:
    case N2D_A8:
    case N2D_R8:
    case N2D_RG16:
    case N2D_INDEX8:
    case N2D_GRAY8:
        break;

    case N2D_YUYV:
    case N2D_UYVY:
    case N2D_AYUV:
    case N2D_YV12:
    case N2D_I420:
    case N2D_NV12:
    case N2D_NV21:
    case N2D_NV16:
    case N2D_NV61:
    case N2D_NV12_10BIT:
    case N2D_NV21_10BIT:
    case N2D_NV16_10BIT:
    case N2D_NV61_10BIT:
    case N2D_P010_MSB:
    case N2D_P010_LSB:
    case N2D_I010:
    case N2D_I010_LSB:
    case N2D_YVYU:
    case N2D_VYUY:

        yuv = N2D_TRUE;
        break;

    default:
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    if (is_yuv != N2D_NULL)
    {
        *is_yuv = yuv;
    }

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

static n2d_error_t gcCheckDstFormat(
    n2d_buffer_format_t format,
    n2d_uint32_t* planenum)
{
    n2d_user_hardware_t* hardware = N2D_NULL;
    n2d_error_t     error;
    n2d_uint32_t    planes = 0;

    gcmGETHARDWARE(hardware);

    switch (format)
    {
    case N2D_RGBA8888:
    case N2D_RGBX8888:
    case N2D_R10G10B10A2:
    case N2D_R5G5B5A1:
    case N2D_R5G5B5X1:
    case N2D_RGBA4444:
    case N2D_RGBX4444:
    case N2D_RGB565:
    case N2D_BGRA8888:
    case N2D_BGRX8888:
    case N2D_B10G10R10A2:
    case N2D_B5G5R5A1:
    case N2D_B5G5R5X1:
    case N2D_BGRA4444:
    case N2D_BGRX4444:
    case N2D_BGR565:
    case N2D_ABGR8888:
    case N2D_XBGR8888:
    case N2D_A2B10G10R10:
    case N2D_A1B5G5R5:
    case N2D_X1B5G5R5:
    case N2D_ABGR4444:
    case N2D_XBGR4444:
    case N2D_ARGB8888:
    case N2D_XRGB8888:
    case N2D_A2R10G10B10:
    case N2D_A1R5G5B5:
    case N2D_X1R5G5B5:
    case N2D_ARGB4444:
    case N2D_XRGB4444:
    case N2D_YUYV:
    case N2D_UYVY:
    case N2D_A8:
    case N2D_R8:
    case N2D_RG16:
    case N2D_RGB888:
    case N2D_RGB888I:
    case N2D_RGB161616I:
    case N2D_ARGB16161616I:
    case N2D_ABGR16161616I:
    case N2D_ARGB8888I:
    case N2D_ABGR8888I:
    case N2D_ARGB16161616F:
    case N2D_ABGR16161616F:
    case N2D_ARGB32323232F:
    case N2D_ABGR32323232F:
    case N2D_GRAY8I:
    case N2D_GRAY8:
    case N2D_GRAY16F:
    case N2D_GRAY32F:
    case N2D_RGB161616F:
    case N2D_RGB323232F:
    case N2D_BGR888:
    case N2D_BGR888I:
    case N2D_BGR161616I:
    case N2D_BGR161616F:
    case N2D_BGR323232F:
    case N2D_YVYU:
    case N2D_VYUY:
        planes = 1;
        break;

    case N2D_NV12:
    case N2D_NV21:
    case N2D_NV16:
    case N2D_NV61:
    case N2D_NV12_10BIT:
    case N2D_NV21_10BIT:
    case N2D_NV16_10BIT:
    case N2D_NV61_10BIT:
    case N2D_P010_MSB:
    case N2D_P010_LSB:
        planes = 2;
        break;

    case N2D_YV12:
    case N2D_I420:
    case N2D_I010:
    case N2D_I010_LSB:
    case N2D_RGB161616F_PLANAR:
    case N2D_RGB323232F_PLANAR:
    case N2D_RGB888_PLANAR:
    case N2D_RGB888I_PLANAR:
    case N2D_RGB161616I_PLANAR:
    case N2D_BGR161616F_PLANAR:
    case N2D_BGR323232F_PLANAR:
    case N2D_BGR888_PLANAR:
    case N2D_BGR888I_PLANAR:
    case N2D_BGR161616I_PLANAR:
        planes = 3;
        break;

    case N2D_AYUV:
        if (!hardware->features[N2D_FEATURE_BGR_PLANAR])
            N2D_ON_ERROR(N2D_NOT_SUPPORTED);
        planes = 3;
        break;

    default:
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    if (planenum)
    {
        *planenum = planes;
    }
    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

static n2d_error_t gcCheckTile(
    n2d_tiling_t      tiling)
{
    n2d_error_t error;

    switch (tiling)
    {
    case N2D_LINEAR:
        break;

    case N2D_TILED:
    case N2D_TILED_8X4:
    case N2D_TILED_4X8:
    case N2D_MULTI_TILED:
    case N2D_MULTI_SUPER_TILED:
    case N2D_TILED_8X8_XMAJOR:
    case N2D_TILED_8X8_YMAJOR:
    case N2D_SUPER_TILED:
    case N2D_YMAJOR_SUPER_TILED:
    case N2D_SUPER_TILED_128B:
    case N2D_SUPER_TILED_256B:
        if (n2d_is_feature_support(N2D_FEATURE_2D_TILING) != N2D_TRUE)
        {
            N2D_ON_ERROR(N2D_NOT_SUPPORTED);
        }
        break;

    case N2D_MINOR_TILED:
        if (n2d_is_feature_support(N2D_FEATURE_2D_MINOR_TILING) != N2D_TRUE ||
            n2d_is_feature_support(N2D_FEATURE_ANDROID_ONLY) == N2D_TRUE)
        {
            N2D_ON_ERROR(N2D_NOT_SUPPORTED);
        }
        break;

    case N2D_TILED_32X4:
    case N2D_TILED_64X4:
        if ((n2d_is_feature_support(N2D_FEATURE_DEC400_COMPRESSION) != N2D_TRUE))
        {
            N2D_ON_ERROR(N2D_NOT_SUPPORTED);
        }
        break;

    default:
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

static n2d_error_t gcCheckDstRotation(
    n2d_orientation_t  orientation,
    n2d_bool_t  isWidthAlign,
    n2d_bool_t  isHeightAlign)
{
    n2d_error_t error;

    switch (orientation)
    {
    case N2D_0:
        break;

    case N2D_90:
    case N2D_FLIP_X:
        if (!isWidthAlign) 
        {
#if N2D_TRACE
            N2D_PRINT("Warning!!\nThe rendering will be error!!\n");
            N2D_PRINT("Rendering will continue!!\n");
#endif
        }
        break;

    case N2D_180:
        if (!isWidthAlign || !isHeightAlign) 
        {
#if N2D_TRACE
            N2D_PRINT("Warning!!\nThe rendering will be error!!\n");
            N2D_PRINT("Rendering will continue!!\n");
#endif
        }
        break;

    case N2D_270:
    case N2D_FLIP_Y:
        if (!isHeightAlign) 
        {
#if N2D_TRACE
            N2D_PRINT("Warning!!\nThe rendering will be error!!\n");
            N2D_PRINT("Rendering will continue!!\n");
#endif
        }
        break;
 
    default:
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

static n2d_bool_t _isMultiPlaneYUV(
    n2d_buffer_format_t format)
{
    FormatInfo_t* FormatInfo = N2D_NULL;

    gcGetFormatInfo(format, &FormatInfo);

    return FormatInfo->formatType == N2D_FORMARTTYPE_YUV && FormatInfo->planeNum > 1;
}

static n2d_error_t gcMonoBlit(
    n2d_user_hardware_t* Hardware,
    n2d_buffer_t* Destination,
    n2d_rectangle_t* DstRect,
    n2d_blend_t             blend
)
{
    n2d_error_t error;
    gcsSURF_INFO* dst;
    gcs2D_MULTI_SOURCE* src;
    gcsRECT* rect;
    gcsRECT dRect, srcOrgRect = {0};

    n2d_int32_t     dst_width, dst_height, i;
    n2d_pointer     streamBits = N2D_NULL;
    n2d_uint32_t    maxLines, lineSize, lines, streamStride;

    n2d_uint32_t    pw = 0, ph = 0;
    n2d_bool_t      ret = N2D_FALSE;
    FormatInfo_t* FormatInfo = N2D_NULL;

    dst = &Hardware->state.dest.dstSurface;
    src = &Hardware->state.multiSrc[Hardware->state.currentSrcIndex];
    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(dst, Destination));

    dst_width = DstRect->width;
    dst_height = DstRect->height;

    N2D_ON_ERROR(gcGetFormatInfo(Destination->format, &FormatInfo));

    if (FormatInfo->planeNum > 1 && blend)
    {
        N2D_ON_ERROR(N2D_NOT_SUPPORTED);
    }

    rect = &src->srcRect;
    srcOrgRect = *rect;
    gcRect2gcsRECT(&dRect, DstRect);

    Hardware->state.dstClipRect = dRect;

    ret = N2D_TRUE;
    rect->left = src->maskPackConfig.streamOffset.x & 7;
    rect->top = 0;
    rect->right = rect->left + dst_width;
    rect->bottom = dst_height;

    if (rect->right <= 8)
    {
        src->srcMonoPack = N2D_PACKED8;
        pw = 1;
        ph = 4;
    }
    else if (rect->right <= 16)
    {
        src->srcMonoPack = N2D_PACKED16;
        pw = 2;
        ph = 2;
    }
    else
    {
        src->srcMonoPack = N2D_UNPACKED;
        pw = gcmALIGN(rect->right, 32) >> 3;
        ph = 1;
    }

    src->srcFgColor = src->maskPackConfig.fgColor;
    src->srcBgColor = src->maskPackConfig.bgColor;
    src->srcRelativeCoord = N2D_FALSE;
    src->srcColorConvert = N2D_TRUE;
    src->srcStream = N2D_TRUE;
    src->srcSurface.format = N2D_INDEX1;
    src->srcType = N2D_SOURCE_MASKED_MONO;

    streamStride = src->maskPackConfig.streamStride;

    streamBits = (n2d_uint8_t*)src->maskPackConfig.streamBits +
        (n2d_size_t)src->maskPackConfig.streamOffset.y * streamStride + (src->maskPackConfig.streamOffset.x >> 3);
    maxLines = ((gcGetMaxDataCount() << 2) / pw) & (~(ph - 1));
    lineSize = gcmALIGN(rect->right, 8) >> 3;
    lines = rect->bottom;
    rect->bottom = 0;

    N2D_ON_ERROR(gcSetAlphaBlend(
        N2D_RGBA8888,
        Destination->format,
        blend));

    src->fgRop = Hardware->fgrop;
    src->bgRop = Hardware->bgrop;

    do {
        n2d_uint8_t* buffer;
        dRect.top += rect->bottom;

        rect->bottom = N2D_MIN(maxLines, lines);
        dRect.bottom = dRect.top + rect->bottom;

        /* Call lower layer to form a StartDE command. */
        N2D_ON_ERROR(gcStartDEStream(
            Hardware,
            &Hardware->state,
            &dRect,
            pw * gcmALIGN(rect->bottom, ph),
            (n2d_pointer*)&buffer
        ));

        for (i = 0; i < rect->bottom; i++)
        {
            n2d_user_os_memory_copy(buffer, streamBits, lineSize);
            buffer += pw;
            streamBits = (n2d_uint8_t*)streamBits + streamStride;
        }

        lines -= rect->bottom;

    } while (lines > 0);

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;

}

static n2d_error_t gcMaskBlit(
    n2d_user_hardware_t* Hardware,
    n2d_buffer_t* Destination,
    n2d_rectangle_t* DstRect,
    n2d_buffer_t* Source,
    n2d_rectangle_t* SrcRect,
    n2d_blend_t             blend
)
{
    n2d_error_t error;
    gcsSURF_INFO* dst;
    gcs2D_MULTI_SOURCE* src;
    gcsRECT* rect;
    gcsRECT dRect, srcOrgRect = {0};

    n2d_int32_t     dst_width, dst_height, i;
    n2d_pointer     streamBits = N2D_NULL;
    n2d_uint32_t    maxLines, lineSize, lines, streamStride;

    n2d_uint32_t    bpp = 0, pw = 0, ph = 0;
    n2d_bool_t      ret = N2D_FALSE;
    n2d_int32_t  offset = 0;
    n2d_uint32_t addValue = 0;
    FormatInfo_t* FormatInfo = N2D_NULL;

    dst = &Hardware->state.dest.dstSurface;
    src = &Hardware->state.multiSrc[Hardware->state.currentSrcIndex];
    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(dst, Destination));

    dst_width = DstRect->width;
    dst_height = DstRect->height;

    N2D_ON_ERROR(gcGetFormatInfo(Destination->format, &FormatInfo));

    if (FormatInfo->planeNum > 1 && blend)
    {
        N2D_ON_ERROR(N2D_NOT_SUPPORTED);
    }

    bpp = FormatInfo->bpp;
    rect = &src->srcRect;
    srcOrgRect = *rect;
    gcRect2gcsRECT(&dRect, DstRect);

    Hardware->state.dstClipRect = dRect;

    ret = N2D_TRUE;
    rect->left = src->maskPackConfig.streamOffset.x & 7;
    rect->top = 0;
    rect->right = rect->left + dst_width;
    rect->bottom = dst_height;

    if (rect->right <= 8)
    {
        src->srcMonoPack = N2D_PACKED8;
        pw = 1;
        ph = 4;
    }
    else if (rect->right <= 16)
    {
        src->srcMonoPack = N2D_PACKED16;
        pw = 2;
        ph = 2;
    }
    else
    {
        src->srcMonoPack = N2D_UNPACKED;
        pw = gcmALIGN(rect->right, 32) >> 3;
        ph = 1;
    }

    if (SrcRect->width != DstRect->width ||
        SrcRect->height != DstRect->height)
    {
        N2D_ON_ERROR(N2D_NOT_SUPPORTED);
    }

    gcmVERIFY_ARGUMENT(Source != N2D_NULL);

    bpp >>= 3;

    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(&src->srcSurface, Source));

    offset = SrcRect->x - rect->left;
    switch (src->srcSurface.rotation)
    {
    case N2D_0:
        addValue = SrcRect->y * src->srcSurface.stride[0] + offset * bpp;
        break;

    case N2D_90:
        addValue = offset * src->srcSurface.stride[0];
        src->srcSurface.alignedWidth -= SrcRect->y;
        break;

    case N2D_180:
        src->srcSurface.alignedWidth -= offset;
        src->srcSurface.alignedHeight -= SrcRect->y;
        break;

    case N2D_270:
        addValue = SrcRect->y * bpp;
        src->srcSurface.alignedHeight -= offset;
        break;

    default:
        N2D_ON_ERROR(N2D_NOT_SUPPORTED);
    }

    src->srcSurface.gpuAddress[0] += addValue;

    src->srcRelativeCoord = N2D_FALSE;
    src->srcStream = N2D_FALSE;
    src->srcType = N2D_SOURCE_MASKED;
    src->srcTransparency = N2D_MASKED;

    streamStride = src->maskPackConfig.streamStride;

    streamBits = (n2d_uint8_t*)src->maskPackConfig.streamBits
        + src->maskPackConfig.streamOffset.y * streamStride
        + (src->maskPackConfig.streamOffset.x >> 3);
    maxLines = ((gcGetMaxDataCount() << 2) / pw) & (~(ph - 1));
    lineSize = gcmALIGN(rect->right, 8) >> 3;
    lines = rect->bottom;
    rect->bottom = 0;

    N2D_ON_ERROR(gcSetAlphaBlend(
        N2D_RGBA8888,
        Destination->format,
        blend));

    do {
        n2d_uint8_t* buffer;

        switch (src->srcSurface.rotation)
        {
        case N2D_0:
            offset = src->srcSurface.stride[0] * rect->bottom;
            break;

        case N2D_90:
            src->srcSurface.alignedWidth -= rect->bottom;
            break;

        case N2D_180:
            src->srcSurface.alignedHeight -= rect->bottom;
            break;

        case N2D_270:
            offset = rect->bottom * bpp;
            break;

        default:
            N2D_ON_ERROR(N2D_NOT_SUPPORTED);
        }

        src->srcSurface.gpuAddress[0] += offset;
        dRect.top += rect->bottom;
        rect->bottom = N2D_MIN(maxLines, lines);
        dRect.bottom = dRect.top + rect->bottom;

        /* Call lower layer to form a StartDE command. */
        N2D_ON_ERROR(gcStartDEStream(
            Hardware,
            &Hardware->state,
            &dRect,
            pw * gcmALIGN(rect->bottom, ph),
            (n2d_pointer*)&buffer
        ));

        for (i = 0; i < rect->bottom; i++)
        {
            n2d_user_os_memory_copy(buffer, streamBits, lineSize);
            buffer += pw;
            streamBits = (n2d_uint8_t*)streamBits + streamStride;
        }

        lines -= rect->bottom;

    } while (lines > 0);

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;

}

static n2d_void _gcInitIdentity(
    n2d_user_hardware_t* hardware,
    n2d_kernel_command_get_hw_info_t* hw_info)
{
    hardware->chipModel = hw_info->chipModel;
    hardware->chipRevision = hw_info->chipRevision;
    hardware->productId = hw_info->productId;
    hardware->cid = hw_info->cid;
    hardware->chipFeatures = hw_info->chipFeatures;
    hardware->chipMinorFeatures = hw_info->chipMinorFeatures;
    hardware->chipMinorFeatures1 = hw_info->chipMinorFeatures1;
    hardware->chipMinorFeatures2 = hw_info->chipMinorFeatures2;
    hardware->chipMinorFeatures3 = hw_info->chipMinorFeatures3;
    hardware->chipMinorFeatures4 = hw_info->chipMinorFeatures4;
}

static n2d_error_t _gcInitEngine(
    gco2D engine,
    n2d_kernel_command_get_hw_info_t* hw_info)
{
    n2d_uint32_t i = 0;
    n2d_error_t error = N2D_SUCCESS;

    for (i = 0; i < g_Engine->coreCount; i++)
    {
        n2d_user_hardware_t* hardware = N2D_NULL;

        hardware = &engine->hardware[i];

        _gcInitIdentity(hardware, hw_info);

        /*Set Core Index*/
        hardware->coreIndex = i;
        /* Initialize the hardware. */
        N2D_ON_ERROR(gcInitHardware(hardware));
    }

on_error:
    return error;
}

static n2d_error_t _gcFreeEngine(
    gco2D engine)
{
    n2d_uint32_t    i;
    n2d_error_t error = N2D_SUCCESS;

    for (i = 0; i < engine->coreCount; ++i)
    {
        n2d_user_hardware_t* hardware = N2D_NULL;

        hardware = &engine->hardware[i];

        if (hardware->state.paletteTable)
        {
            N2D_ON_ERROR(n2d_user_os_free(hardware->state.paletteTable));
            hardware->state.paletteTable = N2D_NULL;
        }

        if (hardware->secureBuffer)
        {
            n2d_user_os_free(hardware->secureBuffer);
        }

        if (hardware->state.enGamma)
        {
            N2D_ON_ERROR(n2d_user_os_free(hardware->state.enGamma));
            hardware->state.enGamma = N2D_NULL;
        }

        if (hardware->state.deGamma)
        {
            N2D_ON_ERROR(n2d_user_os_free(hardware->state.deGamma));
            hardware->state.deGamma = N2D_NULL;
        }

        N2D_FreeKernelArray(hardware->state.filterState);

        /* Close the hardware. */
        N2D_ON_ERROR(gcDeinitHardware(hardware));

    }

    N2D_ON_ERROR(n2d_user_os_free(engine->hardware));
    engine->hardware = N2D_NULL;

on_error:
    return error;
}

n2d_error_t n2d_open(
    n2d_void)
{
    n2d_error_t error;
    n2d_pointer pointer;

    if (s_running == 0)
    {
        n2d_ioctl_interface_t       iface = {0};
        n2d_kernel_command_get_hw_info_t* hw_info = N2D_NULL;

        iface.command = N2D_KERNEL_COMMAND_GET_HW_INFO;
        /*default use device 0 and core 0 */
        iface.dev_id = N2D_DEVICE_0;
        iface.core   = N2D_CORE_0;

        /* Call the kernel .*/
        N2D_ON_ERROR(n2d_user_os_ioctl(&iface));

        hw_info = &iface.u.command_get_hw_info;

#if N2D_TRACE
        gcTrace("%s(%d)\n", __FUNCTION__, __LINE__);
#endif

        N2D_ON_ERROR(n2d_user_os_allocate(sizeof(struct _gco2D), &pointer));
        g_Engine = (struct _gco2D*)pointer;
        n2d_user_os_memory_fill(g_Engine, 0, sizeof(struct _gco2D));

        g_Engine->coreCount = hw_info->dev_core_num;

        /* Setup the the engine object. */
        N2D_ON_ERROR(n2d_user_os_allocate(sizeof(n2d_user_hardware_t) * g_Engine->coreCount, &pointer));
        g_Engine->hardware = pointer;
        n2d_user_os_memory_fill(pointer, 0, sizeof(n2d_user_hardware_t) * g_Engine->coreCount);

        N2D_ON_ERROR(gcInitChipFuncData());

        N2D_ON_ERROR(_gcInitEngine(g_Engine, hw_info));

#ifdef N2D_SUPPORT_MULTI_DEVICE
        {
            n2d_uint32_t loop = 0;

            N2D_ON_ERROR(n2d_user_os_allocate(sizeof(struct _gcoDevice), &pointer));
            g_Device = (struct _gcoDevice*)pointer;
            n2d_user_os_memory_fill(g_Device, 0, sizeof(struct _gcoDevice));

            g_Device->engine[0] = g_Engine;

            /* Setup the the engineex object. */
            g_Device->deviceCount        = hw_info->device_num;
            g_Device->currentDeviceIndex = N2D_ZERO;

            for (loop = 1; loop < g_Device->deviceCount; ++loop)
            {
                N2D_ON_ERROR(n2d_user_os_allocate(sizeof(struct _gco2D), &pointer));
                n2d_user_os_memory_fill(pointer, 0, sizeof(struct _gco2D));
                g_Device->engine[loop] = pointer;

                /* Setup the the engine object. */
                N2D_ON_ERROR(n2d_user_os_allocate(sizeof(n2d_user_hardware_t) * g_Engine->coreCount, &pointer));
                g_Device->engine[loop]->hardware = pointer;
                n2d_user_os_memory_fill(pointer, 0, sizeof(n2d_user_hardware_t) * g_Engine->coreCount);

                g_Device->currentDeviceIndex = loop;
                g_Device->engine[loop]->coreCount = g_Engine->coreCount;
                N2D_ON_ERROR(_gcInitEngine(g_Device->engine[loop], hw_info));
            }

            g_Device->currentDeviceIndex = N2D_DEVICE_0;;
        }
#endif
    }

    s_running++;

    /* Success. */
    return N2D_SUCCESS;

on_error:

#ifdef N2D_SUPPORT_MULTI_DEVICE
    {
        n2d_uint32_t i = 0;
        if (g_Device != N2D_NULL)
        {
            for (; i < g_Device->deviceCount; ++i)
            {
                N2D_ON_ERROR(_gcFreeEngine(g_Device->engine[i]));
                N2D_ON_ERROR(n2d_user_os_free(g_Device->engine[i]));
                g_Device->engine[i] = N2D_NULL;
            }
            g_Device = N2D_NULL;
        }  
    }
#else
    if (g_Engine != N2D_NULL)
    {
        N2D_ON_ERROR(_gcFreeEngine(g_Engine));
        N2D_ON_ERROR(n2d_user_os_free(g_Engine));
    }
#endif
    g_Engine = N2D_NULL;

    return error;
}

n2d_error_t n2d_close(
    n2d_void)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_user_hardware_t* hardware = N2D_NULL;

    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    N2D_ON_ERROR(n2d_commit());

    if (s_running == 1)
    {
        n2d_ioctl_interface_t iface = {0};

        /* Close the dump file. */
        gcmGETHARDWARE(hardware)
        N2D_DUMP_CLOSE(hardware);

#ifdef N2D_SUPPORT_MULTI_DEVICE
        {
            n2d_uint32_t i = 0;

            for (; i < g_Device->deviceCount; ++i)
            {
                N2D_ON_ERROR(_gcFreeEngine(g_Device->engine[i]));
                N2D_ON_ERROR(n2d_user_os_free(g_Device->engine[i]));
                g_Device->engine[i] = N2D_NULL;
            }
        }
#else
        N2D_ON_ERROR(_gcFreeEngine(g_Engine));
        N2D_ON_ERROR(n2d_user_os_free(g_Engine));
#endif
        g_Engine = N2D_NULL;

        iface.command = N2D_KERNEL_COMMAND_CLOSE;
        /* default use device 0 and core 0 */
        iface.dev_id = N2D_DEVICE_0;
        iface.core   = N2D_CORE_0;

        /* Call the kernel. */
        N2D_ON_ERROR(n2d_user_os_ioctl(&iface));
    }

    s_running--;

on_error:
    return error;
}

n2d_error_t n2d_allocate(
    n2d_buffer_t* buffer)
{
    n2d_error_t error;

    n2d_user_hardware_t* hardware = N2D_NULL;

    /* Check the buffer. */
    if ((buffer == N2D_NULL) ||
        (buffer->width <= 0) || (buffer->width > N2D_MAX_WIDTH) ||
        (buffer->height <= 0) || (buffer->height > N2D_MAX_HEIGHT))
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    gcmGETHARDWARE(hardware);

    N2D_ON_ERROR(gcAllocSurfaceBuffer(hardware, buffer));

    /* Compute the surface placement parameters. */
    N2D_ON_ERROR(gcAdjustSurfaceBufferParameters(hardware, buffer));

    /*tileStatusNode*/
    if (buffer->tile_status_config != N2D_TSC_DISABLE)
    {
        N2D_ON_ERROR(gcAllocSurfaceTileStatusBuffer(hardware, buffer));
    }
#if N2D_TRACE
    N2D_PRINT("---------------buffer info----------------\n");
    N2D_PRINT("buffer->format:%d\n", buffer->format);
    N2D_PRINT("buffer->gpu:%u\n", buffer->gpu);
    N2D_PRINT("buffer->memory:%p\n", buffer->memory);
    N2D_PRINT("buffer->uv_gpu[0]:%u\n", buffer->uv_gpu[0]);
    N2D_PRINT("buffer->uv_gpu[1]:%u\n", buffer->uv_gpu[1]);
    N2D_PRINT("buffer->uv_memory[0]:%p\n", buffer->uv_memory[0]);
    N2D_PRINT("buffer->uv_memory[1]:%p\n", buffer->uv_memory[1]);
    N2D_PRINT("-------------------------------------------\n");
#endif 
    /* Success. */
    return N2D_SUCCESS;

on_error:

    n2d_free(buffer);
    return error;
}

n2d_error_t n2d_free(
    n2d_buffer_t* buffer)
{
    n2d_error_t error;
    n2d_user_hardware_t* hardware = NULL;

    /* Check the buffer. */
    if ((N2D_NULL == buffer) || (N2D_INVALID_HANDLE == buffer->handle))
    {
        return N2D_SUCCESS;
    }

    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    gcmGETHARDWARE(hardware);

    N2D_ON_ERROR(gcUnmapMemory(hardware, buffer->handle));
    N2D_ON_ERROR(gcFreeGpuMemory(hardware, buffer->handle));
    buffer->handle = N2D_INVALID_HANDLE;

    /*tilestatus buffer*/
    if (N2D_INVALID_HANDLE != buffer->tile_status_buffer.handle[0])
    {
        /*plane 1*/
        N2D_ON_ERROR(gcUnmapMemory(hardware, buffer->tile_status_buffer.handle[0]));
        N2D_ON_ERROR(gcFreeGpuMemory(hardware, buffer->tile_status_buffer.handle[0]));
        buffer->tile_status_buffer.handle[0] = N2D_INVALID_HANDLE;

        if (N2D_INVALID_HANDLE != buffer->tile_status_buffer.handle[1])
        {
            /*plane 2*/
            N2D_ON_ERROR(gcUnmapMemory(hardware, buffer->tile_status_buffer.handle[1]));
            N2D_ON_ERROR(gcFreeGpuMemory(hardware, buffer->tile_status_buffer.handle[1]));
            buffer->tile_status_buffer.handle[1] = N2D_INVALID_HANDLE;
            if (N2D_INVALID_HANDLE != buffer->tile_status_buffer.handle[2])
            {
                /*plane 3*/
                N2D_ON_ERROR(gcUnmapMemory(hardware, buffer->tile_status_buffer.handle[2]));
                N2D_ON_ERROR(gcFreeGpuMemory(hardware, buffer->tile_status_buffer.handle[2]));
                buffer->tile_status_buffer.handle[2] = N2D_INVALID_HANDLE;
            }
        }
    }

#ifdef N2D_SUPPORT_HISTOGRAM
    /*calc buffer*/
    if (N2D_INVALID_HANDLE != hardware->state.dest.dstSurface.histogram_buffer[0].handle)
    {
        /* plane 1 */
        N2D_ON_ERROR(gcUnmapMemory(hardware,
            hardware->state.dest.dstSurface.histogram_buffer[0].handle));
        N2D_ON_ERROR(gcFreeGpuMemory(hardware,
            hardware->state.dest.dstSurface.histogram_buffer[0].handle));
        hardware->state.dest.dstSurface.histogram_buffer[0].handle = N2D_INVALID_HANDLE;

        if (N2D_INVALID_HANDLE != hardware->state.dest.dstSurface.histogram_buffer[1].handle)
        {
            /* plane 2 */
            N2D_ON_ERROR(gcUnmapMemory(hardware,
                hardware->state.dest.dstSurface.histogram_buffer[1].handle));
            N2D_ON_ERROR(gcFreeGpuMemory(hardware,
                hardware->state.dest.dstSurface.histogram_buffer[1].handle));
            hardware->state.dest.dstSurface.histogram_buffer[1].handle = N2D_INVALID_HANDLE;

            if (N2D_INVALID_HANDLE != hardware->state.dest.dstSurface.histogram_buffer[2].handle)
            {
                /* plane 3 */
                N2D_ON_ERROR(gcUnmapMemory(hardware,
                    hardware->state.dest.dstSurface.histogram_buffer[2].handle));
                N2D_ON_ERROR(gcFreeGpuMemory(hardware,
                    hardware->state.dest.dstSurface.histogram_buffer[2].handle));
                hardware->state.dest.dstSurface.histogram_buffer[2].handle = N2D_INVALID_HANDLE;
            }
        }
    }
#endif

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

n2d_error_t _mapMemory(n2d_uintptr_t handle, n2d_uintptr_t* gpu, n2d_pointer* memory)
{
    n2d_user_hardware_t* hardware = N2D_NULL;
    n2d_ioctl_interface_t iface = {0};
    n2d_error_t error = N2D_SUCCESS;

    gcmGETHARDWARE(hardware);

    iface.core = g_Engine->currentCoreId;

    if (handle)
    {
        N2D_ON_ERROR(gcMapMemory(hardware, handle, &iface));

        *gpu = (n2d_uint32_t)iface.u.command_map.address;
        *memory = (n2d_pointer)iface.u.command_map.logical;
    }

on_error:
    return error;
}

n2d_error_t n2d_wrap(n2d_user_memory_desc_t* memDesc, n2d_uintptr_t* handle)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_ioctl_interface_t iface = {0};

    iface.command = N2D_KERNEL_COMMAND_WRAP_USER_MEMORY;
    iface.core = g_Engine->currentCoreId;

    iface.u.command_wrap_user_memory.fd_handle = memDesc->handle;
    iface.u.command_wrap_user_memory.flag = memDesc->flag;
    iface.u.command_wrap_user_memory.logical = memDesc->logical;
    iface.u.command_wrap_user_memory.physical = memDesc->physical;
    iface.u.command_wrap_user_memory.size = memDesc->size;

    n2d_get_device_index(&iface.dev_id);

    /* Call kernel driver. */
    N2D_ON_ERROR(n2d_user_os_ioctl(&iface));

    /* Get wrapped handle. */
    *handle = iface.u.command_wrap_user_memory.handle;

on_error:
    return error;
}

n2d_error_t n2d_map(
    n2d_buffer_t* buffer)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_uint32_t bits = 0;
    n2d_user_hardware_t* hardware = N2D_NULL;

    /* Check the buffer. */
    if ((buffer == N2D_NULL) ||
        (buffer->width <= 0) || (buffer->width > N2D_MAX_WIDTH) ||
        (buffer->height <= 0) || (buffer->height > N2D_MAX_HEIGHT))
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    gcmGETHARDWARE(hardware);

    /* Set the stride. */
    if (buffer->stride == 0)
    {
        N2D_ON_ERROR(gcConvertFormat(
            buffer->format,
            &bits));

        buffer->stride = gcmALIGN(buffer->width * bits / 8, 64);
    }

    /* Since the memory of three planes is continuous, we just need to map once.
       Then adjust the memory address and assign to each plane */
    N2D_ON_ERROR(_mapMemory(buffer->handle, &buffer->gpu, &buffer->memory));

    /* For tilestatus, Y and UV each have a section of memory, we need to map separately */
    N2D_ON_ERROR(_mapMemory(buffer->tile_status_buffer.handle[0],
        &buffer->tile_status_buffer.gpu_addr[0], &buffer->tile_status_buffer.memory[0]));
    N2D_ON_ERROR(_mapMemory(buffer->tile_status_buffer.handle[1],
        &buffer->tile_status_buffer.gpu_addr[1], &buffer->tile_status_buffer.memory[1]));

    N2D_ON_ERROR(gcAdjustSurfaceBufferParameters(hardware, buffer));

on_error:
    return error;
}

n2d_error_t n2d_unmap(
    n2d_buffer_t* buffer)
{
    n2d_error_t error;
    n2d_user_hardware_t* hardware = N2D_NULL;
    /* Check the buffer. */
    if ((buffer == N2D_NULL) || (buffer->handle == N2D_INVALID_HANDLE))
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    gcmGETHARDWARE(hardware);

    N2D_ON_ERROR(gcUnmapMemory(hardware, buffer->handle));
    N2D_ON_ERROR(gcUnmapMemory(hardware, buffer->tile_status_buffer.handle[0]));
    N2D_ON_ERROR(gcUnmapMemory(hardware, buffer->tile_status_buffer.handle[1]));

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

n2d_error_t n2d_commit(
    n2d_void)
{
    n2d_error_t error;

    N2D_ON_ERROR(n2d_commit_ex(N2D_TRUE));

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

n2d_bool_t _isSetHistogram(n2d_user_hardware_t* hardware)
{
#ifdef N2D_SUPPORT_HISTOGRAM
    return (hardware->state.dest.histogramCalcInfo.enable || hardware->state.dest.histogramEqualInfo.enable);
#else
    return N2D_FALSE;
#endif
}

n2d_bool_t _isCombinedMode(gce2D_COMMAND command, n2d_user_hardware_t* hardware, n2d_buffer_t* dst, n2d_rectangle_t* dst_rect)
{
    n2d_bool_t isFilterBlitMirror;

    isFilterBlitMirror = command == gcv2D_FILTER_BLT &&
        hardware->state.multiSrc[hardware->state.currentSrcIndex].horMirror;

    /*Due to the limitation of YUV format,splitting is avoided when the multicoreMode
    is combined mode and the rect_width is 2.*/
    if (hardware->multicoreMode == N2D_COMBINED && dst != N2D_NULL && gcIsYUVFormat(dst->format) &&
        dst_rect != N2D_NULL && dst_rect->width == 2)
    {
        hardware->cancelChipEnable = N2D_TRUE;
        hardware->syncMultiCore = N2D_FALSE;
        return N2D_FALSE;
    }
    
    hardware->cancelChipEnable = N2D_FALSE;
    hardware->multicoreIndex = 0;

    return g_Engine->coreCount > 1 && !isFilterBlitMirror && 
        hardware->multicoreMode != N2D_INDEPENDENT && (!_isSetHistogram(hardware));
}

n2d_void _splitRectangle(
    IN gcsRECT_PTR Rect,
    IN n2d_uint32_t SplitXNum,
    IN n2d_uint32_t SplitYNum,
    IN OUT gcsRECT_PTR* SplitRects)
{
    n2d_uint32_t StepX, StepY;
    n2d_uint32_t subWidth, subHeight;
    n2d_uint32_t aligedWidth, aligedHeight;

    N2D_ASSERT(Rect != N2D_NULL);
    N2D_ASSERT(SplitXNum >= 1);
    N2D_ASSERT(SplitYNum >= 1);

    subWidth = (Rect->right - Rect->left) / SplitXNum;
    subHeight = (Rect->bottom - Rect->top) / SplitYNum;
    aligedWidth = (Rect->right - Rect->left) % SplitXNum;
    aligedHeight = (Rect->bottom - Rect->top) % SplitYNum;

    for (StepX = 0; StepX < SplitXNum; ++StepX)
    {
        for (StepY = 0; StepY < SplitYNum; ++StepY)
        {
            (*SplitRects)->left = Rect->left + StepX * subWidth;
            (*SplitRects)->top = Rect->top + StepY * subHeight;
            (*SplitRects)->right = (*SplitRects)->left + subWidth + aligedWidth == (n2d_uint32_t)Rect->right
                ? Rect->right : (*SplitRects)->left + subWidth;
            (*SplitRects)->bottom = (*SplitRects)->top + subHeight + aligedHeight
                ? Rect->bottom : (*SplitRects)->top + subHeight;

            (*SplitRects)++;
        }
    }

    *SplitRects = (*SplitRects) - (SplitXNum * SplitYNum);

    return;
}

n2d_void _mulcoreCombinedMode_horMirrorBlit(gcsRECT* sRect, gcsRECT* dRect)
{
    n2d_uint32_t clipLeftOffset = 0, clipTopOffset = 0;
    n2d_state_t* state;

    state = &g_Engine->hardware[g_Engine->currentCoreId].state;

    /* Mirror: just clip area do mirror, different from flip with all surface. So we should just split clip area in src/dst */
    if (state->multiSrc[state->currentSrcIndex].horMirror)
    {
        if (state->dstClipRect.left > dRect->left)
        {
            clipLeftOffset = state->dstClipRect.left - dRect->left;
            dRect->left = state->dstClipRect.left;
        }

        if (state->dstClipRect.right < dRect->right)
        {
            dRect->right = state->dstClipRect.right;
        }

        if (state->dstClipRect.top > dRect->top)
        {
            clipTopOffset = state->dstClipRect.top - dRect->top;
            dRect->top = state->dstClipRect.top;
        }

        if (state->dstClipRect.bottom < dRect->bottom)
        {
            dRect->bottom = state->dstClipRect.bottom;
        }
    }

    sRect->left += clipLeftOffset;
    sRect->top += clipTopOffset;
    sRect->right = sRect->left + (dRect->right - dRect->left);
    sRect->bottom = sRect->top + (dRect->bottom - dRect->top);
}

n2d_bool_t gcIsYUVFormat(
    n2d_buffer_format_t format)
{
    n2d_bool_t ret = N2D_FALSE;
    FormatInfo_t* FormatInfo = N2D_NULL;

    gcGetFormatInfo(format, &FormatInfo);

    if (N2D_FORMARTTYPE_YUV == FormatInfo->formatType)
        ret = N2D_TRUE;

    return ret;
}

n2d_void _mulcoreCombinedMode_setInitError(
    n2d_bool_t GDIStretch,
    n2d_uint32_t currentSrcIndex,
    gcsMULSRC_COMBINEDMODE_STATE* combModeState,
    gcsRECT* SplitSrcRectL,
    gcsRECT* SplitSrcRectR,
    gcsRECT* SplitDstRectL,
    gcsRECT* SplitDstRectR)
{
    n2d_int32_t hfact, vfact, hSou, hNor, vSou, vNor, hInit, vInit;
    n2d_int32_t dw, sw, dh, sh, tempErr, hErr = 0;
    n2d_uint32_t iterativeTimesLeft, iterativeTimes, indexH, srcRightX, loop, index;
    n2d_bool_t horMirror;

    horMirror = g_Engine->hardware[g_Engine->currentCoreId].state.multiSrc[currentSrcIndex].horMirror;

    if (!GDIStretch)
    {
        dw = SplitDstRectR->right - SplitDstRectL->left - 1;
        dh = SplitDstRectR->bottom - SplitDstRectR->top - 1;
        sw = SplitSrcRectR->right - SplitSrcRectL->left - 1;
        sh = SplitSrcRectR->bottom - SplitSrcRectR->top - 1;

        hfact = (sw << 16) / dw;
        vfact = (sh << 16) / dh;

        hNor = ((hfact >> 16) * dw - sw) << 1;
        hSou = hNor + (dw << 1);
        hInit = hNor + dw;

        vNor = ((vfact >> 16) * dh - sh) << 1;
        vSou = vNor + (dh << 1);
        vInit = vNor + dh;
    }
    else
    {
        dw = SplitDstRectR->right - SplitDstRectL->left;
        dh = SplitDstRectR->bottom - SplitDstRectR->top;
        sw = SplitSrcRectR->right - SplitSrcRectL->left;
        sh = SplitSrcRectR->bottom - SplitSrcRectR->top;

        hfact = (sw << 16) / dw;
        vfact = (sh << 16) / dh;

        hNor = (hfact >> 16) * dw - sw;
        hSou = hInit = hNor + dw;

        vNor = (vfact >> 16) * dh - sh;
        vSou = vInit = vNor + dh;
    }

    tempErr = hInit;
    srcRightX = SplitSrcRectL->left;
    iterativeTimesLeft = horMirror ? (SplitDstRectR->right - SplitDstRectR->left) : (SplitDstRectL->right - SplitDstRectL->left);
    iterativeTimes = SplitDstRectR->right - SplitDstRectL->left;
    loop = horMirror ? iterativeTimes : iterativeTimesLeft;
    for (indexH = 0; indexH < loop; indexH++)
    {
        if (tempErr <= 0)
        {
            tempErr += hSou;
            srcRightX += ((hfact >> 16) + 1);
        }
        else
        {
            tempErr += hNor;
            srcRightX += (hfact >> 16);
        }

        if (horMirror && (((indexH == (iterativeTimesLeft - 2)) && (SplitDstRectR->right - SplitDstRectL->left) % 2 == 0) ||
            ((indexH == (iterativeTimesLeft - 3)) && (SplitDstRectR->right - SplitDstRectL->left) % 2 != 0)))
        {
            SplitSrcRectL->right = srcRightX + 1;
        }

        if (indexH == (iterativeTimesLeft - 1))
        {
            hErr = tempErr;
            SplitSrcRectR->left = srcRightX;
        }

        if (horMirror && (indexH == (iterativeTimes - 2)))
        {
            SplitSrcRectR->right = srcRightX + 1;
        }
    }

    if (horMirror)
    {
        combModeState[1].hInit = hInit;
        combModeState[0].hInit = hErr;
        if (sw != dw && (SplitDstRectR->right - SplitDstRectL->left) % 2 != 0)
        {
            SplitDstRectL->right++;
            SplitDstRectR->left++;
        }
    }
    else
    {
        combModeState[1].hInit = hErr;
        combModeState[0].hInit = hInit;
    }

    for (index = 0; index < g_Engine->coreCount; index++)
    {
        combModeState[index].hfact = hfact;
        combModeState[index].vfact = vfact;
        combModeState[index].hNor = hNor;
        combModeState[index].vNor = vNor;
        combModeState[index].hSou = hSou;
        combModeState[index].vSou = vSou;
        combModeState[index].vInit = vInit;
    }
}

n2d_void _mulcoreCombinedMode_mltsrcblit(
    n2d_state_t* state,
    gcsRECT* splitedSrcRects,
    gcsRECT* splitedDstRects,
    gcsMULSRC_COMBINEDMODE_STATE* combModeState)
{
    if (state->multiSrc[state->currentSrcIndex].enableGDIStretch)
    {
        _mulcoreCombinedMode_setInitError(N2D_TRUE, state->currentSrcIndex, combModeState,
            &splitedSrcRects[0], &splitedSrcRects[1], &splitedDstRects[0], &splitedDstRects[1]);
    }
    else
    {
        _mulcoreCombinedMode_setInitError(N2D_FALSE, state->currentSrcIndex, combModeState,
            &splitedSrcRects[0], &splitedSrcRects[1], &splitedDstRects[0], &splitedDstRects[1]);
    }
}

n2d_error_t _calculateSplitRect(
    gcsRECT_PTR sRect,
    n2d_buffer_t* source,
    gcsRECT_PTR dRect,
    n2d_buffer_t* dst,
    gcsRECT_PTR  DstSubRect,
    gcsRECT_PTR* splitedDstRects,
    gcsRECT_PTR* splitedSrcRects,
    gce2D_COMMAND command,
    n2d_bool_t* useSrc)
{
    n2d_uint32_t splitXNum;
    n2d_uint32_t splitYNum;
    n2d_pointer pointer = N2D_NULL;
    n2d_uint32_t coreIndex = 0;
    n2d_error_t   error = N2D_SUCCESS;

    splitXNum = g_Engine->coreCount > 1 ? 2 : 1;
    splitYNum = g_Engine->coreCount <= 2 ? 1 : 2;

    N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsRECT) * splitXNum * splitYNum, &pointer));
    n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsRECT) * splitXNum * splitYNum);
    *splitedDstRects = (gcsRECT_PTR)pointer;

    gcGetResourceUsage(
        g_Engine->hardware[coreIndex].state.
        multiSrc[g_Engine->hardware[coreIndex].state.currentSrcIndex].fgRop,
        g_Engine->hardware[coreIndex].state.
        multiSrc[g_Engine->hardware[coreIndex].state.currentSrcIndex].bgRop,
        g_Engine->hardware[coreIndex].state.
        multiSrc[g_Engine->hardware[coreIndex].state.currentSrcIndex].srcTransparency,
        useSrc, N2D_NULL, N2D_NULL);

    if (command == gcv2D_FILTER_BLT)
    {
        DstSubRect
        ? _splitRectangle(DstSubRect, splitXNum, splitYNum, splitedDstRects)
        : _splitRectangle(dRect, splitXNum, splitYNum, splitedDstRects);
    }
    else
    {
        pointer = N2D_NULL;

        N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsRECT) * splitXNum * splitYNum, &pointer));
        n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsRECT) * splitXNum * splitYNum);
        *splitedSrcRects = (gcsRECT_PTR)pointer;

        if (command == gcv2D_BLT && *useSrc)
        {
            _mulcoreCombinedMode_horMirrorBlit(sRect, dRect);
        }

        _splitRectangle(dRect, splitXNum, splitYNum, splitedDstRects);

        if (*useSrc && command != gcv2D_CLEAR)
        {
            _splitRectangle(sRect, splitXNum, splitYNum, splitedSrcRects);
        }

        if (gcIsYUVFormat(dst->format) && ((*splitedDstRects)[0].right % 2 != 0))
        {
            (*splitedDstRects)[0].right--;
            (*splitedDstRects)[1].left--;

            if (command == gcv2D_BLT)
            {
                (*splitedSrcRects)[0].right--;
                (*splitedSrcRects)[1].left--;
            }
        }
    }

on_error:
    return error;
}

n2d_void _mulcoreCombinedMode_dstRect(
    gcs2D_State_PTR state,
    gce2D_COMMAND command,
    gcsRECT* splitedSrcRects,
    gcsRECT* splitedDstRects,
    gcsRECT* dRect,
    gcsRECT* subDRect,
    n2d_uint32_t coreIndex,
    n2d_bool_t useSrc)
{
    if (command == gcv2D_FILTER_BLT)
    {
        splitedDstRects[coreIndex].left -= subDRect ? 0 : dRect->left;
        splitedDstRects[coreIndex].top -= subDRect ? 0 : dRect->top;
        splitedDstRects[coreIndex].right -= subDRect ? 0 : dRect->left;
        splitedDstRects[coreIndex].bottom -= subDRect ? 0 : dRect->top;
    }
    else
    {
        *dRect = state->multiSrc[state->currentSrcIndex].horMirror ?
            splitedDstRects[g_Engine->coreCount - coreIndex - 1] : splitedDstRects[coreIndex];

        if (useSrc && command != gcv2D_CLEAR)
        {
            state->multiSrc[state->currentSrcIndex].srcRect
                = splitedSrcRects[coreIndex]; 
        }
    }
}

n2d_error_t _multisrcSplitRectAlloc(
    n2d_uint32_t   maxSrc,
    gcsRECT_PTR   dstArea,
    gcsRECT_PTR* splitedDstRects,
    gcsRECT_PTR** splitedSrcRects,
    gcsRECT_PTR** splitedDstSubRects)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_uint32_t k = 0;
    n2d_pointer pointer = N2D_NULL;
    n2d_uint32_t splitXNum;
    n2d_uint32_t splitYNum;
    gcsSURF_INFO* surface;

    splitXNum = g_Engine->coreCount > 1 ? 2 : 1;
    splitYNum = g_Engine->coreCount <= 2 ? 1 : 2;
    surface = &g_Engine->hardware[g_Engine->currentCoreId].state.dest.dstSurface;

    dstArea->right = surface->alignedWidth;
    dstArea->bottom = surface->alignedHeight;

    N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsRECT) * splitXNum * splitYNum, &pointer));
    n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsRECT) * splitXNum * splitYNum);
    *splitedDstRects = pointer;

    pointer = N2D_NULL;
    N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsRECT_PTR) * g_Engine->coreCount, &pointer));
    n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsRECT_PTR) * g_Engine->coreCount);
    *splitedSrcRects = pointer;

    for (k = 0; k < g_Engine->coreCount; k++)
    {
        pointer = N2D_NULL;
        N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsRECT) * maxSrc, &pointer));
        n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsRECT) * maxSrc);
        (*splitedSrcRects)[k] = pointer;
    }

    pointer = N2D_NULL;
    N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsRECT_PTR) * g_Engine->coreCount, &pointer));
    n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsRECT_PTR) * g_Engine->coreCount);
    *splitedDstSubRects = pointer;

    for (k = 0; k < g_Engine->coreCount; k++)
    {
        pointer = N2D_NULL;
        N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsRECT) * maxSrc, &pointer));
        n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsRECT) * maxSrc);
        (*splitedDstSubRects)[k] = pointer;
    }

on_error:
    return error;
}

n2d_void _calculatePosInDstRect(
    gcsRECT_PTR SrcRect,
    gcsRECT_PTR SplitedDstRect,
    n2d_rec_pos_t* Pos)
{
    if (g_Engine->coreCount == 2)
    {
        *Pos = SrcRect->right <= SplitedDstRect[0].right ? N2D_LEFT
            : SrcRect->left >= SplitedDstRect[1].left ? N2D_RIGHT : N2D_CROSS;
    }
    else if (g_Engine->coreCount == 4)
    {
        *Pos = SrcRect->right < SplitedDstRect[0].right
            && SrcRect->bottom < SplitedDstRect[0].bottom ? N2D_LEFT_TOP
            : SrcRect->left > SplitedDstRect[1].left
            && SrcRect->bottom < SplitedDstRect[1].bottom ? N2D_RIGHT_TOP
            : SrcRect->right < SplitedDstRect[2].right
            && SrcRect->top > SplitedDstRect[2].top ? N2D_LEFT_BOTTOM
            : SrcRect->left > SplitedDstRect[3].left
            && SrcRect->top > SplitedDstRect[3].top ? N2D_RIGHT_BOTTOM
            : N2D_CROSS;
    }
}

n2d_void _splitRectangleByPos(
    gcsRECT_PTR Rect,
    gcsRECT_PTR PosRects,
    gcsRECT_PTR SplitRects)
{
    if (g_Engine->coreCount == 2)
    {
        SplitRects[0].left = Rect->left;
        SplitRects[0].right = PosRects[0].right;
        SplitRects[0].top = Rect->top;
        SplitRects[0].bottom = Rect->bottom;
        SplitRects[1].left = PosRects[1].left;
        SplitRects[1].right = Rect->right;
        SplitRects[1].top = Rect->top;
        SplitRects[1].bottom = Rect->bottom;
    }
}

n2d_error_t _splitMultisrcRect(
    n2d_uint32_t  maxSrc,
    gcsRECT_PTR* splitedDstRects,
    gcsRECT_PTR** splitedSrcRects,
    gcsRECT_PTR** splitedDstSubRects)
{
    n2d_error_t error = N2D_SUCCESS;
    gcsRECT_PTR srcRect = N2D_NULL;
    gcsRECT_PTR dstRect = N2D_NULL;
    n2d_rec_pos_t pos = N2D_NONE;
    n2d_uint32_t i;
    n2d_uint32_t coreIndex;
    n2d_state_t* state = &g_Engine->hardware[g_Engine->currentCoreId].state;
    n2d_uint32_t srcMask;

    srcMask = state->srcMask;

    for (i = 0; i < maxSrc; i++)
    {
        srcRect = &state->multiSrc[i].srcRect;
        dstRect = &state->multiSrc[i].dstRect;
        pos = N2D_NONE;

        if (!(srcMask & (1 << i)))
        {
            continue;
        }
        _calculatePosInDstRect((dstRect->right != dstRect->left) ? dstRect : srcRect, *splitedDstRects, &pos);

        switch (pos)
        {
        case N2D_LEFT:
        case N2D_LEFT_TOP:
            state->multiSrc[i].combModeState.isCross = N2D_FALSE;
            (*splitedSrcRects)[0][i] = *srcRect;
            (*splitedDstSubRects)[0][i] = (dstRect->right != dstRect->left) ? *dstRect : *srcRect;

            for (coreIndex = 1; coreIndex < g_Engine->coreCount; coreIndex++)
            {
                (*splitedSrcRects)[coreIndex][i].left = 0;
                (*splitedSrcRects)[coreIndex][i].right = 0;
                (*splitedSrcRects)[coreIndex][i].top = 0;
                (*splitedSrcRects)[coreIndex][i].bottom = 0;

                (*splitedDstSubRects)[coreIndex][i].left = 0;
                (*splitedDstSubRects)[coreIndex][i].right = 0;
                (*splitedDstSubRects)[coreIndex][i].top = 0;
                (*splitedDstSubRects)[coreIndex][i].bottom = 0;
            }
            break;
        case N2D_RIGHT:
        case N2D_RIGHT_TOP:
            state->multiSrc[i].combModeState.isCross = N2D_FALSE;
            (*splitedSrcRects)[1][i] = *srcRect;
            (*splitedDstSubRects)[1][i] = (dstRect->right != dstRect->left) ? *dstRect : *srcRect;

            for (coreIndex = 0; coreIndex < g_Engine->coreCount; coreIndex++)
            {
                if (coreIndex == 1)
                {
                    continue;
                }
                (*splitedSrcRects)[coreIndex][i].left = 0;
                (*splitedSrcRects)[coreIndex][i].right = 0;
                (*splitedSrcRects)[coreIndex][i].top = 0;
                (*splitedSrcRects)[coreIndex][i].bottom = 0;
            }
            break;
        case N2D_LEFT_BOTTOM:
            state->multiSrc[i].combModeState.isCross = N2D_FALSE;
            (*splitedSrcRects)[2][i] = *srcRect;
            (*splitedDstSubRects)[2][i] = (dstRect->right != dstRect->left) ? *dstRect : *srcRect;

            for (coreIndex = 0; coreIndex < g_Engine->coreCount; coreIndex++)
            {
                if (coreIndex == 2)
                {
                    continue;
                }
                (*splitedSrcRects)[coreIndex][i].left = 0;
                (*splitedSrcRects)[coreIndex][i].right = 0;
                (*splitedSrcRects)[coreIndex][i].top = 0;
                (*splitedSrcRects)[coreIndex][i].bottom = 0;
            }
            break;
        case N2D_RIGHT_BOTTOM:
            state->multiSrc[i].combModeState.isCross = N2D_FALSE;
            (*splitedSrcRects)[3][i] = *srcRect;
            (*splitedDstSubRects)[3][i] = (dstRect->right != dstRect->left) ? *dstRect : *srcRect;

            for (coreIndex = 0; coreIndex < g_Engine->coreCount - 1; coreIndex++)
            {
                (*splitedSrcRects)[coreIndex][i].left = 0;
                (*splitedSrcRects)[coreIndex][i].right = 0;
                (*splitedSrcRects)[coreIndex][i].top = 0;
                (*splitedSrcRects)[coreIndex][i].bottom = 0;
            }
            break;
        case N2D_CROSS:
        {
            gcsRECT_PTR tempSplitedDstRects = N2D_NULL;
            n2d_pointer pointer = N2D_NULL;

            state->multiSrc[i].combModeState.isCross = N2D_TRUE;

            N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsRECT) * 2, &pointer));
            n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsRECT) * 2);
            tempSplitedDstRects = pointer;

            _splitRectangleByPos((dstRect->right != dstRect->left) ? dstRect : srcRect, *splitedDstRects, tempSplitedDstRects);

            (*splitedSrcRects)[0][i] = (*splitedSrcRects)[1][i] = *srcRect;
            (*splitedSrcRects)[0][i].right = (*splitedSrcRects)[1][i].left
                = (*splitedSrcRects)[0][i].left + ((*splitedSrcRects)[1][i].right - (*splitedSrcRects)[0][i].left)
                * (tempSplitedDstRects[0].right - tempSplitedDstRects[0].left)
                / (tempSplitedDstRects[1].right - tempSplitedDstRects[0].left);

            for (coreIndex = 0; coreIndex < g_Engine->coreCount; coreIndex++)
            {
                (*splitedDstSubRects)[coreIndex][i] = tempSplitedDstRects[coreIndex];
            }

            if (state->multiSrc[i].horMirror)
            {
                gcsRECT tempRect;
                (*splitedSrcRects)[0][i].right = (*splitedSrcRects)[1][i].left
                    = (*splitedSrcRects)[0][i].left + ((*splitedSrcRects)[1][i].right - (*splitedSrcRects)[1][i].left);

                tempRect = (*splitedSrcRects)[0][i];
                (*splitedSrcRects)[0][i] = (*splitedSrcRects)[1][i];
                (*splitedSrcRects)[1][i] = tempRect;
            }

            N2D_ON_ERROR(n2d_user_os_free(tempSplitedDstRects));
            tempSplitedDstRects = N2D_NULL;
        }
        break;
        default:
            break;
        }
    }

on_error:
    return error;
}

n2d_error_t _calculateMultisrcSplitRect(
    n2d_uint32_t   maxSrc,
    gcsRECT_PTR* splitedDstRects,
    gcsRECT_PTR** splitedSrcRects,
    gcsRECT_PTR** splitedDstSubRects)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_uint32_t splitXNum;
    n2d_uint32_t splitYNum;
    gcsSURF_INFO * surface = NULL;
    n2d_user_hardware_t * hardware = NULL;
    gcsRECT dstArea = {0, 0, 0, 0};

    splitXNum = g_Engine->coreCount > 1 ? 2 : 1;
    splitYNum = g_Engine->coreCount <= 2 ? 1 : 2;

    gcmGETHARDWARE(hardware);
    
    surface = &hardware->state.dest.dstSurface;
    dstArea.right = surface->alignedWidth;
    dstArea.bottom = surface->alignedHeight;

    N2D_ON_ERROR(_multisrcSplitRectAlloc(maxSrc, &dstArea, splitedDstRects, splitedSrcRects, splitedDstSubRects));

    _splitRectangle(&dstArea, splitXNum, splitYNum, splitedDstRects);

    N2D_ON_ERROR(_splitMultisrcRect(maxSrc, splitedDstRects, splitedSrcRects, splitedDstSubRects));

on_error:
    return error;
}

n2d_void _adjustMultisrcSplitRect(
    n2d_uint32_t coreIndex,
    n2d_uint32_t maxSrc,
    n2d_uint32_t srcMask,
    n2d_state_t* state,
    gcsRECT_PTR* splitedSrcRects,
    gcsRECT_PTR* splitedDstSubRects)
{
    n2d_uint32_t i = 0;

    for (i = 0; i < maxSrc; i++)
    {
        if (srcMask & (1 << i))
        {
            state->multiSrc[i].srcRect = splitedSrcRects[coreIndex][i];
            state->multiSrc[i].dstRect = splitedDstSubRects[coreIndex][i];
        }
    }
}

n2d_error_t n2d_fill(
    n2d_buffer_t* dst,
    n2d_rectangle_t* dst_rect,
    n2d_color_t color,
    n2d_blend_t blend)
{
    n2d_error_t error = N2D_SUCCESS;
    gcsRECT rect;
    gcsSURF_INFO* dstSurface;
    n2d_state_t* state;
    n2d_uint32_t    planes;
    n2d_user_hardware_t* hardware = N2D_NULL;
    gce2D_COMMAND  command = gcv2D_CLEAR;
    n2d_bool_t  useSrc = N2D_FALSE;
    gcsRECT_PTR splitedDstRects = N2D_NULL;
    gcsRECT_PTR splitedSrcRects = N2D_NULL;
    n2d_bool_t  useCombineMode = N2D_FALSE;
    n2d_uint32_t coreIndex = 0;
    n2d_uint32_t core_count = 1;
    n2d_uint32_t loop = 1;
    n2d_rectangle_t tempDstRect = {0};
    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    /* Check the buffer. */
    if (dst == N2D_NULL)
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }
    if (N2D_NULL != dst_rect) {
        N2D_ON_ERROR(checkRectangle(dst, dst_rect, &tempDstRect));
        dst_rect = &tempDstRect;
    }
    gcmGETHARDWARE(hardware);

    n2d_get_core_count(&core_count);

    useCombineMode = _isCombinedMode(command, hardware, dst, dst_rect);

    N2D_ON_ERROR(gcCheckDstFormat(dst->format, &planes));

    N2D_ON_ERROR(gcCheckTile(dst->tiling));
    N2D_ON_ERROR(gcCheckDstRotation(dst->orientation, dst->width == dst->alignedw, dst->height == dst->alignedh));

    state = &hardware->state;
    dstSurface = &state->dest.dstSurface;


    N2D_ON_ERROR(gcSetAlphaBlend(
        N2D_RGBA8888,
        dst->format,
        blend));

    /* Set the clipping area and dest rectangle. */
    rect.left = 0;
    rect.top = 0;
    rect.right = dst->width;
    rect.bottom = dst->height;

    rect = gcRotateRect(
        dst->width,
        dst->height,
        dst->orientation,
        rect,
        dstSurface,
        N2D_TRUE,
        N2D_NULL,
        N2D_NULL);

    state->dstClipRect = rect;

    if (dst_rect != N2D_NULL)
    {
        gcRect2gcsRECT(&rect, dst_rect);
    }

    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(dstSurface, dst));

    if (useCombineMode)
    {
        loop = 2;

        N2D_ON_ERROR(_calculateSplitRect(N2D_NULL, N2D_NULL, &rect, dst,
            N2D_NULL, &splitedDstRects, &splitedSrcRects, command, &useSrc));
    }

    /* Set the target format. */
    state->dest.dstSurface.format = dst->format;

    state->clearColor = color;

    for (; coreIndex < loop; coreIndex++)
    {
        if (useCombineMode)
        {
            _mulcoreCombinedMode_dstRect(state, command, N2D_NULL, splitedDstRects,
                &rect, N2D_NULL, coreIndex, useSrc);

            hardware->multicoreIndex = coreIndex;
            hardware->syncMultiCore = ((coreIndex + 1) == core_count) ? N2D_TRUE : N2D_FALSE;
        }

        /* Clear. */
        N2D_ON_ERROR(gcClearRectangle(
            hardware,
            state,
            1,
            &rect));
    }

on_error:

    if (useCombineMode)
    {
        if (splitedSrcRects != N2D_NULL)
        {
            n2d_user_os_free(splitedSrcRects);
            splitedSrcRects = N2D_NULL;
        }
        if (splitedDstRects != N2D_NULL)
        {
            n2d_user_os_free(splitedDstRects);
            splitedDstRects = N2D_NULL;
        }
    }

    return error;
}

n2d_error_t n2d_blit(
    n2d_buffer_t* dst,
    n2d_rectangle_t* dst_rect,
    n2d_buffer_t* src,
    n2d_rectangle_t* src_rect,
    n2d_blend_t     blend)
{
    n2d_error_t   error = N2D_SUCCESS;
    gcsRECT rect, tmprect;
    gcsSURF_INFO* dstSurface;
    n2d_state_t* state;
    n2d_int32_t src_width, src_height;
    n2d_int32_t dst_width, dst_height;
    n2d_bool_t      is_src_yuv;
    n2d_uint32_t    planes;
    gcs2D_MULTI_SOURCE* currentSrc = N2D_NULL;
    n2d_user_hardware_t* hardware = N2D_NULL;
    gce2D_COMMAND       command = gcv2D_BLT;
    gcsRECT_PTR splitedSrcRects = N2D_NULL;
    gcsRECT_PTR splitedDstRects = N2D_NULL;
    n2d_bool_t  useSrc = N2D_TRUE;
    n2d_bool_t  useCombineMode = N2D_FALSE;
    n2d_uint32_t coreIndex = 0;
    n2d_uint32_t core_count = 1;
    n2d_uint32_t loop = 1;
    gcsMULSRC_COMBINEDMODE_STATE* combModeState = N2D_NULL;
    n2d_rectangle_t tempDstRect = { 0 }, tempSrcRect = { 0 };
    n2d_bool_t saveEnableGDIStretch = N2D_FALSE;
    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    gcmGETHARDWARE(hardware);

    n2d_get_core_count(&core_count);

    useCombineMode = _isCombinedMode(command, hardware, dst, dst_rect);

    /* Check the argument. */
    gcmVERIFY_ARGUMENT(dst != N2D_NULL);
    if (N2D_NULL != dst_rect) {
        N2D_ON_ERROR(checkRectangle(dst, dst_rect, &tempDstRect));
        dst_rect = &tempDstRect;
    }

    if (N2D_NULL != src && N2D_NULL != src_rect) {
        N2D_ON_ERROR(checkRectangle(src, src_rect, &tempSrcRect));
        src_rect = &tempSrcRect;
    }
    /*maskblit,*/
    if ((&hardware->state.multiSrc[hardware->state.currentSrcIndex].maskPackConfig) != N2D_NULL
        && hardware->features[N2D_FEATURE_TRANSPARENCY_MASK])
    {
        if (src == N2D_NULL)
        {
            if (useCombineMode)
            {
                hardware->syncMultiCore = N2D_TRUE;
            }

            N2D_ON_ERROR(gcMonoBlit(hardware, dst, dst_rect, blend));
            return N2D_SUCCESS;
        }
        else if (src->srcType == N2D_SOURCE_MASKED)
        {
            if (useCombineMode)
            {
                hardware->syncMultiCore = N2D_TRUE;
            }

            N2D_ON_ERROR(gcMaskBlit(hardware, dst, dst_rect, src, src_rect, blend));
            return N2D_SUCCESS;
        }
    }

    gcmVERIFY_ARGUMENT(src != N2D_NULL);

    /* don't support blend when dst is multiplane YUV format */
    if (_isMultiPlaneYUV(dst->format) && N2D_BLEND_NONE != blend)
    {
        N2D_ON_ERROR(N2D_NOT_SUPPORTED);
    }

    N2D_ON_ERROR(gcCheckSrcFormat(src->format, &is_src_yuv));
    N2D_ON_ERROR(gcCheckTile(src->tiling));

    N2D_ON_ERROR(gcCheckDstFormat(dst->format, &planes));
    N2D_ON_ERROR(gcCheckTile(dst->tiling));
    N2D_ON_ERROR(gcCheckDstRotation(dst->orientation, dst->width == dst->alignedw, dst->height == dst->alignedh));

    state = &hardware->state;
    dstSurface = &state->dest.dstSurface;
    currentSrc = &state->multiSrc[state->currentSrcIndex];
    saveEnableGDIStretch = currentSrc->enableGDIStretch;
    currentSrc->enableGDIStretch = N2D_FALSE;

    N2D_ON_ERROR(gcSetAlphaBlend(
        N2D_RGBA8888,
        dst->format,
        blend));

    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(dstSurface, dst));
    dst_width = dst->width;
    dst_height = dst->height;

    rect.left = 0;
    rect.top = 0;
    rect.right = dst_width;
    rect.bottom = dst_height;

    rect = gcRotateRect(
        dst_width,
        dst_height,
        dst->orientation,
        rect,
        dstSurface,
        N2D_TRUE,
        &dst_width,
        &dst_height
    );

    state->dstClipRect = rect;

    if (dst_rect != N2D_NULL)
    {
        tmprect = rect;

        dst_width = dst_rect->width;
        dst_height = dst_rect->height;

        gcRect2gcsRECT(&rect, dst_rect);

        rect = gcRectIntersect(rect, tmprect);

    }

    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(&currentSrc->srcSurface, src));

    src_width = src->width;
    src_height = src->height;

    currentSrc->srcRect.left = 0;
    currentSrc->srcRect.top = 0;
    currentSrc->srcRect.right = src_width;
    currentSrc->srcRect.bottom = src_height;

    currentSrc->srcRect = gcRotateRect(
        src_width,
        src_height,
        src->orientation,
        currentSrc->srcRect,
        &currentSrc->srcSurface,
        N2D_FALSE,
        &src_width,
        &src_height);

    if (src_rect != N2D_NULL)
    {
        tmprect = currentSrc->srcRect;

        src_width = src_rect->width;
        src_height = src_rect->height;

        gcSrcRectAlign(src->width, src->height, src->orientation, &currentSrc->srcSurface, src_rect);

        gcRect2gcsRECT(&currentSrc->srcRect, src_rect);

        currentSrc->srcRect = gcRectIntersect(currentSrc->srcRect, tmprect);

    }

    currentSrc->srcType = N2D_SOURCE_DEFAULT;

    /* Set the target format. */
    state->dest.dstSurface.format = dst->format;

    if ((src_width != dst_width) || (src_height != dst_height))
    {
        currentSrc->horFactor =
            gcGetStretchFactor(N2D_FALSE, src_width, dst_width);

        currentSrc->verFactor =
            gcGetStretchFactor(N2D_FALSE, src_height, dst_height);

        command = gcv2D_STRETCH;
    }

    if (useCombineMode)
    {
        loop = 2;

        N2D_ON_ERROR(_calculateSplitRect(&currentSrc->srcRect, src, &rect, dst,
            N2D_NULL, &splitedDstRects, &splitedSrcRects, command, &useSrc));
    }

    if (_isSetHistogram(hardware) && hardware->multicoreMode == N2D_COMBINED)
    {
        hardware->syncMultiCore = N2D_TRUE;
    }

    currentSrc->srcType = N2D_SOURCE_DEFAULT;

    /* Set the target format. */
    state->dest.dstSurface.format = dst->format;

    for (; coreIndex < loop; coreIndex++)
    {
        if (useCombineMode)
        {
            _mulcoreCombinedMode_dstRect(state, command, splitedSrcRects, splitedDstRects,
                &rect, N2D_NULL, coreIndex, useSrc);

            hardware->multicoreIndex = coreIndex;
            hardware->syncMultiCore = ((coreIndex + 1) == core_count) ? N2D_TRUE : N2D_FALSE;
        }

        if (command == gcv2D_MULTI_SOURCE_BLT)
        {
            state->multiSrc[state->currentSrcIndex].dstRect = rect;
            state->multiSrc[state->currentSrcIndex].combModeState = combModeState[coreIndex];
        }

        N2D_ON_ERROR(gcStartDE(
            hardware,
            state,
            command,
            0,
            N2D_NULL,
            1,
            &rect));
    }

    if (command == gcv2D_MULTI_SOURCE_BLT)
    {
        n2d_user_os_free(combModeState);
        combModeState = N2D_NULL;

        hardware->stretchMultisrcBlit = N2D_FALSE;
        state->multiSrc[state->currentSrcIndex].dstRect.left = 0;
        state->multiSrc[state->currentSrcIndex].dstRect.top = 0;
        state->multiSrc[state->currentSrcIndex].dstRect.right = 0;
        state->multiSrc[state->currentSrcIndex].dstRect.bottom = 0;
    }

on_error:

    if (useCombineMode)
    {
        if (splitedSrcRects != N2D_NULL)
        {
            n2d_user_os_free(splitedSrcRects);
            splitedSrcRects = N2D_NULL;
        }
        if (splitedDstRects != N2D_NULL)
        {
            n2d_user_os_free(splitedDstRects);
            splitedDstRects = N2D_NULL;
        }
    }

    if (currentSrc != N2D_NULL)
    {
        currentSrc->enableGDIStretch = saveEnableGDIStretch;
    }
    
    return error;
}

n2d_error_t n2d_line(
    n2d_buffer_t* destination,
    n2d_point_t start,
    n2d_point_t end,
    n2d_rectangle_t* clip,
    n2d_color_t color,
    n2d_blend_t blend)
{
    n2d_error_t error;
    gcsRECT position, rect;
    gcsSURF_INFO* dst;
    n2d_state_t* state;
    n2d_uint32_t    planes;
    gcs2D_MULTI_SOURCE* currentSrc;
    n2d_user_hardware_t* hardware = N2D_NULL;
    n2d_bool_t  useCombineMode = N2D_FALSE;
    gce2D_COMMAND  command = gcv2D_LINE;

    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    gcmGETHARDWARE(hardware);

    useCombineMode = _isCombinedMode(command, hardware, N2D_NULL, N2D_NULL);

    /* Check the buffer. */
    if (destination == N2D_NULL)
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    N2D_ON_ERROR(gcCheckDstFormat(destination->format, &planes));
    N2D_ON_ERROR(gcCheckTile(destination->tiling));
    N2D_ON_ERROR(gcCheckDstRotation(destination->orientation, destination->width == destination->alignedw, destination->height == destination->alignedh));

    state = &hardware->state;
    dst = &state->dest.dstSurface;

    N2D_ON_ERROR(gcSetAlphaBlend(
        N2D_RGBA8888,
        destination->format,
        blend));

    position.left = start.x;
    position.top = start.y;
    position.right = end.x;
    position.bottom = end.y;

    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(dst, destination));

    rect.left = 0;
    rect.top = 0;
    rect.right = destination->width;
    rect.bottom = destination->height;

    rect = gcRotateRect(
        destination->width,
        destination->height,
        destination->orientation,
        rect,
        dst,
        N2D_TRUE,
        N2D_NULL,
        N2D_NULL);

    if (clip != N2D_NULL)
    {
        gcRect2gcsRECT(&state->dstClipRect, clip);

        state->dstClipRect = gcRectIntersect(state->dstClipRect, rect);
    }
    else
    {
        state->dstClipRect = rect;
    }

    currentSrc = &state->multiSrc[state->currentSrcIndex];
    /* Set the solid color using a monochrome stream. */
    currentSrc->srcType = N2D_SOURCE_MASKED_MONO;
    currentSrc->srcStream = N2D_FALSE;
    currentSrc->srcRect.left = 0;
    currentSrc->srcRect.right = 0;
    currentSrc->srcRect.top = 0;
    currentSrc->srcRect.bottom = 0;

    currentSrc->fgRop = 0xcc;
    currentSrc->bgRop = 0xcc;

    /* Set the target format. */
    state->dest.dstSurface.format = destination->format;

    if (useCombineMode)
    {
        hardware->syncMultiCore = N2D_TRUE;
    }

    /* Draw the lines. */
    N2D_ON_ERROR(gcStartDELine(
        hardware,
        state,
        gcv2D_LINE,
        1,
        &position,
        1,
        (n2d_uint32_t*)&color
    ));

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

n2d_error_t n2d_set_source(
    n2d_buffer_t* source,
    n2d_rectangle_t* src_rect,
    n2d_rectangle_t* to_dst)
{
    n2d_error_t             error;
    n2d_state_t* state;
    gcsRECT                 rect, tmprect;
    n2d_int32_t             src_width, src_height;
    n2d_bool_t              is_yuv;
    gcs2D_MULTI_SOURCE* currentSrc;
    n2d_user_hardware_t* hardware = N2D_NULL;

    gcmGETHARDWARE(hardware);

    N2D_ASSERT(source != N2D_NULL);
    N2D_ASSERT(to_dst != N2D_NULL);

    if ((hardware->state.dest.dstSurface.tile_status_config == N2D_TSC_DEC_COMPRESSED)
        && !hardware->features[N2D_FEATURE_ANDROID_ONLY]
        && ((source->format != N2D_BGRA8888) && (source->format != N2D_BGRX8888)))
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    N2D_ON_ERROR(gcCheckSrcFormat(source->format, &is_yuv));
    N2D_ON_ERROR(gcCheckTile(source->tiling));

    state = &hardware->state;
    currentSrc = &state->multiSrc[state->currentSrcIndex];

    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(&currentSrc->srcSurface, source));

    src_width = source->width;
    src_height = source->height;

    rect.left = 0;
    rect.top = 0;
    rect.right = src_width;
    rect.bottom = src_height;

    currentSrc->srcRect = gcRotateRect(
        src_width,
        src_height,
        source->orientation,
        rect,
        &currentSrc->srcSurface,
        N2D_FALSE,
        &src_width,
        &src_height);

    if (src_rect != N2D_NULL)
    {
        tmprect = currentSrc->srcRect;

        src_width = src_rect->width;
        src_height = src_rect->height;

        gcSrcRectAlign(source->width, source->height, source->orientation, &currentSrc->srcSurface, src_rect);

        gcRect2gcsRECT(&currentSrc->srcRect, src_rect);

        tmprect = gcRectIntersect(currentSrc->srcRect, tmprect);

        if (!gcRectSame(currentSrc->srcRect, tmprect))
        {
            N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
        }
    }

    currentSrc->srcType = N2D_SOURCE_DEFAULT;

    /* config in n2d_draw_state*/
    currentSrc->fgRop = hardware->fgrop;
    currentSrc->bgRop = hardware->bgrop;

    currentSrc->enableGDIStretch = N2D_TRUE;

    gcRect2gcsRECT(&rect, to_dst);

    currentSrc->dstRect = rect;

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}


/*******************************************************************************
**
**  n2d_multisource_blit
**
**  Multi blit with multi sources.
**
**  INPUT:
**
**      n2d_buffer_t *destination
**          destination buffer.
**
**      n2d_int32_t sourceMask
**          Indicate which source of the total 8 would be used to do
**          MultiSrcBlit(composition). Bit N represents the source index N.
**
**  OUTPUT:
**
**      Nothing.
*/
n2d_error_t n2d_multisource_blit(
    n2d_buffer_t* destination,
    n2d_int32_t     sourceMask)
{
    n2d_error_t     error = N2D_SUCCESS;
    gcsRECT         rect, tmprect, dstrect;
    gcsSURF_INFO* dst, * src;
    n2d_state_t* state;
    n2d_int32_t     dst_width, dst_height;
    n2d_uint32_t    planes;
    n2d_int32_t     maxSrc = 0, i = 0;
    n2d_user_hardware_t* hardware = N2D_NULL;
    gce2D_COMMAND  command = gcv2D_MULTI_SOURCE_BLT;
    gcsRECT_PTR* splitedSrcRects = N2D_NULL;
    gcsRECT_PTR* splitedDstSubRects = N2D_NULL;
    gcsRECT_PTR splitedDstRects = N2D_NULL;
    n2d_bool_t  useCombineMode = N2D_FALSE;
    n2d_uint32_t coreIndex = 0, loop = 1, core_count = 1;
    gcsMULSRC_COMBINEDMODE_STATE** combModeState = N2D_NULL;
    gcsRECT* SplitSrcRectL = N2D_NULL;
    gcsRECT* SplitSrcRectR = N2D_NULL;
    gcsRECT* SplitDstRectL = N2D_NULL;
    gcsRECT* SplitDstRectR = N2D_NULL;

    gcmGETHARDWARE(hardware);

    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    n2d_get_core_count(&core_count);

    useCombineMode = _isCombinedMode(command, hardware, N2D_NULL, N2D_NULL);

    /* Check the argument. */
    gcmVERIFY_ARGUMENT(destination != N2D_NULL);

    if ((hardware->state.dest.dstSurface.tile_status_config == N2D_TSC_DEC_COMPRESSED)
        && !hardware->features[N2D_FEATURE_ANDROID_ONLY]
        && ((destination->format != N2D_BGRA8888) && (destination->format != N2D_BGRX8888)))
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    if (hardware->features[N2D_FEATURE_2D_MULTI_SOURCE_BLT])
    {
        maxSrc = 8;
    }
    else
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    if ((maxSrc > gcdMULTI_SOURCE_NUM)
        || (sourceMask & (~0U << maxSrc))
        || !(sourceMask & (~(~0U << maxSrc))))
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    N2D_ON_ERROR(gcCheckDstFormat(destination->format, &planes));
    N2D_ON_ERROR(gcCheckTile(destination->tiling));
    N2D_ON_ERROR(gcCheckDstRotation(destination->orientation, destination->width == destination->alignedw, destination->height == destination->alignedh));

    state = &hardware->state;
    dst = &state->dest.dstSurface;

    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(dst, destination));
    /* Set the target format. */
    state->dest.dstSurface.format = destination->format;

    dst_width = destination->width;
    dst_height = destination->height;

    rect.left = 0;
    rect.top = 0;
    rect.right = dst_width;
    rect.bottom = dst_height;

    rect = gcRotateRect(
        dst_width,
        dst_height,
        destination->orientation,
        rect,
        dst,
        N2D_TRUE,
        &dst_width,
        &dst_height
    );

    for (i = 0; i < maxSrc; i++)
    {
        if (!(sourceMask & (1 << i)))
        {
            continue;
        }

        src = &hardware->state.multiSrc[i].srcSurface;
        dstrect = hardware->state.multiSrc[i].dstRect;
        tmprect = gcRectIntersect(dstrect, rect);

        if (!gcRectSame(dstrect, tmprect))
        {
            N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
        }

    }

    state->srcMask = sourceMask;

    if (useCombineMode)
    {
        loop = 2;

        N2D_ON_ERROR(_calculateMultisrcSplitRect(maxSrc, &splitedDstRects, &splitedSrcRects, &splitedDstSubRects));
    }
    
    if (useCombineMode)
    {
        n2d_pointer pointer = N2D_NULL;

        N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsMULSRC_COMBINEDMODE_STATE*) * maxSrc, &pointer));
        n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsMULSRC_COMBINEDMODE_STATE*) * maxSrc);
        combModeState = pointer;
        for (i = 0; i < maxSrc; i++)
        {
            pointer = N2D_NULL;
            N2D_ON_ERROR(n2d_user_os_allocate(N2D_SIZEOF(gcsMULSRC_COMBINEDMODE_STATE) * g_Engine->coreCount, &pointer));
            n2d_user_os_memory_fill(pointer, 0x0, N2D_SIZEOF(gcsMULSRC_COMBINEDMODE_STATE) * g_Engine->coreCount);
            combModeState[i] = pointer;
        }
        for (i = 0; i < maxSrc; i++)
        {
            if (!((sourceMask & (1 << i)) && state->multiSrc[i].combModeState.isCross))
            {
                continue;
            }
            if ((state->multiSrc[i].srcRect.right - state->multiSrc[i].srcRect.left) 
                != (state->multiSrc[i].dstRect.right - state->multiSrc[i].dstRect.left)
                || (state->multiSrc[i].srcRect.bottom - state->multiSrc[i].srcRect.top)
                != (state->multiSrc[i].dstRect.bottom - state->multiSrc[i].dstRect.top))
            {
                SplitSrcRectL = &splitedSrcRects[0][i];
                SplitSrcRectR = &splitedSrcRects[1][i];
                SplitDstRectL = &splitedDstSubRects[0][i];
                SplitDstRectR = &splitedDstSubRects[1][i];
                _mulcoreCombinedMode_setInitError(N2D_TRUE, i, combModeState[i],
                    SplitSrcRectL, SplitSrcRectR, SplitDstRectL, SplitDstRectR);
                hardware->stretchMultisrcBlit = N2D_TRUE;
            }           
        }
        
    }

    for (; coreIndex < loop; coreIndex++)
    {
        if (useCombineMode)
        {
            _adjustMultisrcSplitRect(coreIndex, maxSrc, sourceMask,
                state, splitedSrcRects, splitedDstSubRects);

            hardware->multicoreIndex = coreIndex;
            hardware->syncMultiCore = ((coreIndex + 1) == core_count) ? N2D_TRUE : N2D_FALSE;
            
            for (i = 0; i < maxSrc; i++)
            {
                if (!(sourceMask & (1 << i)))
                {
                    continue;
                }
                combModeState[i][coreIndex].isCross = state->multiSrc[i].combModeState.isCross;
                state->multiSrc[i].combModeState = combModeState[i][coreIndex];
            }
        }

        N2D_ON_ERROR(gcStartDE(
            hardware,
            state,
            gcv2D_MULTI_SOURCE_BLT,
            0,
            N2D_NULL,
            0,
            N2D_NULL));
    }

on_error:

    if (useCombineMode)
    {
        if (splitedSrcRects != N2D_NULL)
        {
            for (i = 0; i < (n2d_int32_t)core_count; i++)
            {
                if (splitedSrcRects[i] != N2D_NULL)
                    n2d_user_os_free(splitedSrcRects[i]);
                splitedSrcRects[i] = N2D_NULL;
            }
            n2d_user_os_free(splitedSrcRects);
            splitedSrcRects = N2D_NULL;
        }
        if (splitedDstRects != N2D_NULL)
        {
            n2d_user_os_free(splitedDstRects);
            splitedDstRects = N2D_NULL;
        }
        if (splitedDstSubRects != N2D_NULL)
        {
            for (i = 0; i < (n2d_int32_t)core_count; i++)
            {
                if (splitedDstSubRects[i] != N2D_NULL)
                    n2d_user_os_free(splitedDstSubRects[i]);
                splitedDstSubRects[i] = N2D_NULL;
            }
            n2d_user_os_free(splitedDstSubRects);
            splitedDstSubRects = N2D_NULL;
        }
        if (combModeState != N2D_NULL)
        {
            for (i = 0; i < maxSrc; i++)
            {
                if (combModeState[i] != N2D_NULL)
                    n2d_user_os_free(combModeState[i]);
                combModeState[i] = N2D_NULL;
            }
            n2d_user_os_free(combModeState);
            combModeState = N2D_NULL;
            hardware->stretchMultisrcBlit = N2D_FALSE;
        }
    }

    return error;

}

/*******************************************************************************
**
**  n2d_filterblit
**
**  Filter blit.
**
**  INPUT:
**
**      n2d_buffer_t *destination,
**          destination buffer.
**
**      n2d_buffer_t *destination
**          Coordinates of the entire destination image.
**
**      n2d_rectangle_t *destination_subrectangle
**          Coordinates of a sub area within the destination to render.
**          If destination_subrectangle is N2D_NULL, the complete image will be rendered
**          using coordinates set by DstRect.
**          If destination_subrectangle is not N2D_NULL and DstSubRect and DstRect are
**          no equal, DstSubRect is assumed to be within DstRect and
**          will be used to render the sub area only.
**
**      n2d_buffer_t *source
**          source buffer.
**
**      n2d_rectangle_t *source_rectangle
**          Coordinates of the entire source image.
**
**      n2d_blend_t blend
**          alphablend mode.
**
**  OUTPUT:
**
**      Nothing.
*/
n2d_error_t n2d_filterblit(
    n2d_buffer_t* dst,
    n2d_rectangle_t* dst_rect,
    n2d_rectangle_t* dst_subRect,
    n2d_buffer_t* src,
    n2d_rectangle_t* src_rect,
    n2d_blend_t         blend
)
{
    n2d_error_t         error = N2D_SUCCESS;
    gcsSURF_INFO* dstSurface = N2D_NULL;
    n2d_state_t* state = N2D_NULL;
    n2d_bool_t          is_src_yuv = N2D_FALSE;
    gcs2D_MULTI_SOURCE* currentSrc = N2D_NULL;
    gcsRECT             dstSubRect = {0};
    gcsRECT_PTR         pDstSubRect = N2D_NULL;
    n2d_user_hardware_t* hardware = N2D_NULL;
    gcsRECT_PTR splitedSrcRects = N2D_NULL;
    gcsRECT_PTR splitedDstRects = N2D_NULL;
    gcsRECT rect;
    gce2D_COMMAND  command = gcv2D_FILTER_BLT;
    n2d_bool_t  useSrc = N2D_TRUE;
    n2d_bool_t  useCombineMode = N2D_FALSE;
    n2d_uint32_t coreIndex = 0;
    n2d_uint32_t core_count = 1;
    n2d_uint32_t loop = 1;
    n2d_rectangle_t tempDstRect = { 0 }, tempSrcRect = { 0 };
    n2d_bool_t saveEnableGDIStretch = N2D_FALSE;

    gcmGETHARDWARE(hardware);

    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    n2d_get_core_count(&core_count);

    useCombineMode = _isCombinedMode(command, hardware, dst, dst_rect);

    /* Check the argument. */
    gcmVERIFY_ARGUMENT(src != N2D_NULL);
    gcmVERIFY_ARGUMENT(dst != N2D_NULL);
    gcmVERIFY_ARGUMENT(src_rect != N2D_NULL);
    gcmVERIFY_ARGUMENT(dst_rect != N2D_NULL);

    N2D_ON_ERROR(checkRectangle(src, src_rect, &tempSrcRect));
    src_rect = &tempSrcRect;
    N2D_ON_ERROR(checkRectangle(dst, dst_rect, &tempDstRect));
    dst_rect = &tempDstRect;

#if NANO2D_VERSION_MAJOR >= 3
    /* don't support blend when dst is multiplane YUV format */
    if (_isMultiPlaneYUV(dst->format) && N2D_BLEND_NONE != blend)
#else
    /* don't support rotation/blend when dst is multiplane YUV format */
    if (_isMultiPlaneYUV(dst->format) && (N2D_0 != dst->orientation || N2D_BLEND_NONE != blend))
#endif
    {
        N2D_ON_ERROR(N2D_NOT_SUPPORTED);
    }

    N2D_ON_ERROR(gcCheckSrcFormat(src->format, &is_src_yuv));
    N2D_ON_ERROR(gcCheckTile(src->tiling));

    N2D_ON_ERROR(gcCheckDstFormat(dst->format, N2D_NULL));
    N2D_ON_ERROR(gcCheckTile(dst->tiling));
    N2D_ON_ERROR(gcCheckDstRotation(dst->orientation, dst->width == dst->alignedw, dst->height == dst->alignedh));

    state = &hardware->state;
    dstSurface = &state->dest.dstSurface;
    currentSrc = &state->multiSrc[state->currentSrcIndex];
    saveEnableGDIStretch = currentSrc->enableGDIStretch;
    currentSrc->enableGDIStretch = N2D_FALSE;

    N2D_ON_ERROR(gcSetAlphaBlend(
        N2D_RGBA8888,
        dst->format,
        blend));

    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(dstSurface, dst));
    gcRect2gcsRECT(&state->dstClipRect, dst_rect);
    rect = state->dstClipRect;

    N2D_ON_ERROR(gcConvertBufferToSurfaceBuffer(&currentSrc->srcSurface, src));
    gcSrcRectAlign(src->width, src->height, src->orientation, &currentSrc->srcSurface, src_rect);
    gcRect2gcsRECT(&currentSrc->srcRect, src_rect);

    currentSrc->srcType = N2D_SOURCE_DEFAULT;
    currentSrc->fgRop = hardware->fgrop;
    currentSrc->bgRop = hardware->bgrop;

    /* Set the target format. */
    state->dest.dstSurface.format = dst->format;

    if (N2D_NULL != dst_subRect) {
        gcRect2gcsRECT(&dstSubRect, dst_subRect);
        pDstSubRect = &dstSubRect;
    }

    if (useCombineMode)
    {
        loop = 2;

        N2D_ON_ERROR(_calculateSplitRect(&currentSrc->srcRect, src, &rect, dst,
            pDstSubRect, &splitedDstRects, &splitedSrcRects, command, &useSrc));
    }

    if (_isSetHistogram(hardware) && hardware->multicoreMode == N2D_COMBINED)
    {
        hardware->syncMultiCore = N2D_TRUE;
    }

    for (; coreIndex < loop; coreIndex++)
    {
        if (useCombineMode)
        {
            _mulcoreCombinedMode_dstRect(state, command, N2D_NULL, splitedDstRects,
                &rect, pDstSubRect, coreIndex, useSrc);

            hardware->multicoreIndex = coreIndex;
            hardware->syncMultiCore = ((coreIndex + 1) == core_count) ? N2D_TRUE : N2D_FALSE;
        }

        N2D_ON_ERROR(gcFilterBlit(
            hardware,
            state,
            &currentSrc->srcSurface,
            &state->dest.dstSurface,
            &currentSrc->srcRect,
            &rect,
            useCombineMode
            ? &splitedDstRects[coreIndex]
            : pDstSubRect));
    }

on_error:

    if (useCombineMode)
    {
        if (splitedSrcRects != N2D_NULL)
        {
            n2d_user_os_free(splitedSrcRects);
            splitedSrcRects = N2D_NULL;
        }
        if (splitedDstRects != N2D_NULL)
        {
            n2d_user_os_free(splitedDstRects);
            splitedDstRects = N2D_NULL;
        }
    }

    if (currentSrc != N2D_NULL)
    {
        currentSrc->enableGDIStretch = saveEnableGDIStretch;
    }

    return error;
}


/*******************************************************************************
**
**  n2d_load_palette
**
**  Load 256-entry color table for INDEX8 source surfaces.
**
**  INPUT:
**
**      n2d_uint32_t first_index
**          The index to start loading from (0..255).
**
**      n2d_uint32_t index_count
**          The number of indices to load (first_index + index_count <= 256).
**
**      n2d_pointer color_table
**          Pointer to the color table to load. The value of the pointer should
**          be set to the first value to load no matter what the value of
**          FirstIndex is. The table must consist of 32-bit entries that contain
**          color values in either ARGB8 or the destination color format
**          (see color_convert).
**
**      n2d_bool_t color_convert
**          If set to N2D_TRUE, the 32-bit values in the table are assumed to be
**          in ARGB8 format and will be converted by the hardware to the
**          destination format as needed.
**          If set to N2D_FALSE, the 32-bit values in the table are assumed to be
**          preconverted to the destination format.
**
**  OUTPUT:
**
**      Nothing.
*/
n2d_error_t n2d_load_palette(
    n2d_uint32_t first_index,
    n2d_uint32_t index_count,
    n2d_pointer color_table,
    n2d_bool_t  color_convert
)
{
    n2d_error_t error;
    n2d_state_t* state;
    n2d_user_hardware_t* hardware = N2D_NULL;

    gcmGETHARDWARE(hardware);

    N2D_ASSERT(hardware != N2D_NULL);

    /* Check the context. */
    N2D_ON_ERROR(gcCheckContext());

    /* Verify the arguments. */
    if (color_table == N2D_NULL)
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    if ((index_count > 256) || (first_index > 256))
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }


    state = &hardware->state;

    if (state->paletteTable == N2D_NULL)
    {
        n2d_pointer pointer = N2D_NULL;
        N2D_ON_ERROR(n2d_user_os_allocate(sizeof(n2d_uint32_t) * 256, &pointer));
        state->paletteTable = pointer;
    }

    n2d_user_os_memory_copy(state->paletteTable, color_table, index_count * 4);
    state->paletteIndexCount = index_count;
    state->paletteFirstIndex = first_index;
    state->paletteConvert = color_convert;
    state->paletteProgram = N2D_TRUE;

    return N2D_SUCCESS;

on_error:
    /* Return status. */
    return error;
}

/*******************************************************************************
**
**  n2d_is_feature_support
**
**  query the feature support information.
**
**  INPUT:
**
**      n2d_feature_t feature
**          N2D hardware feature name.
**
**
**  RETURN:
**
**  n2d_bool_t,
**      N2D_TRUE, support the queried feature
**      N2D_FALSE, cannot support the feature
*/
n2d_bool_t n2d_is_feature_support(
    n2d_feature_t feature)
{
    n2d_user_hardware_t* hardware = N2D_NULL;

    gcmGETHARDWARE(hardware);

    if (feature >= N2D_FEATURE_COUNT || feature < N2D_ZERO)
        return N2D_FALSE;

    return hardware->features[feature];
}

n2d_void n2d_get_core_count(n2d_uint32_t* val)
{
    *val = g_Engine->coreCount;
}

n2d_void n2d_get_core_index(n2d_core_id_t* val)
{
    *val = g_Engine->currentCoreId;
}

n2d_void n2d_get_device_count(n2d_uint32_t* val)
{
#ifdef N2D_SUPPORT_MULTI_DEVICE
    *val = g_Device->deviceCount;
#else
    *val = 1;
#endif
}

n2d_void n2d_get_device_index(n2d_device_id_t* val)
{
#ifdef N2D_SUPPORT_MULTI_DEVICE
    *val = g_Device ? g_Device->currentDeviceIndex : N2D_DEVICE_0;
#else
    *val = N2D_DEVICE_0;
#endif
}

/*******************************************************************************
**
**  n2d_switch_device
**
**  switch to device that next use.
**
**  INPUT:
**
**      which device next use
**
**
**  OUTPUT:
**
**      Nothing.
*/
n2d_error_t n2d_switch_device(
    n2d_device_id_t deviceId)
{
#ifdef N2D_SUPPORT_MULTI_DEVICE
    N2D_ASSERT(g_Device != N2D_NULL);
    N2D_ASSERT(deviceId >= 0 && deviceId < (n2d_int32_t)g_Device->deviceCount);

    g_Device->currentDeviceIndex = deviceId;
    g_Engine = g_Device->engine[g_Device->currentDeviceIndex];
#endif
    return N2D_SUCCESS;
}

/*******************************************************************************
**
**  n2d_switch_core
**
**  switch to core that next use.
**
**  INPUT:
**
**      which core next use
**
**
**  OUTPUT:
**
**      Nothing.
*/
n2d_error_t n2d_switch_core(
    n2d_core_id_t coreId)
{
    n2d_user_hardware_t* hardware = N2D_NULL;

    N2D_ASSERT(coreId >= 0 && coreId < (n2d_int32_t)g_Engine->coreCount);
    g_Engine->currentCoreId = coreId;

    gcmGETHARDWARE(hardware);
    hardware->coreIndex = (n2d_uint32_t)coreId;

    return N2D_SUCCESS;
}

/*******************************************************************************
**
**  n2d_commit_ex
**
**  commit command buffer to HW.
**
**  INPUT
**
**      stall
**          Whether to wait for HW to complete
**
*/
n2d_error_t n2d_commit_ex(
    n2d_bool_t stall)
{
    return n2d_commit_ex2(stall, N2D_INFINITE);
}

n2d_error_t n2d_commit_ex2(
    n2d_bool_t stall,
    n2d_uint32_t wait)
{
    n2d_error_t error;
    n2d_user_hardware_t* hardware = N2D_NULL;

    gcmGETHARDWARE(hardware);

    N2D_PERF_TIME_STAMP_PRINT(__FUNCTION__, "START");

    N2D_ON_ERROR(gcCommitCmdBuf(hardware));

    if (stall)
    {
        N2D_ON_ERROR(gcCommitSignal(hardware));

        N2D_ON_ERROR(gcWaitSignal(hardware, hardware->buffer.command_buffer_tail->stall_signal, wait));
    }
    N2D_PERF_TIME_STAMP_PRINT(__FUNCTION__, "END");

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;

}

/*******************************************************************************
**
**  n2d_set
**
**  Configure various parameters,the parameter type can refer to n2d_state_type_t
**  the parameter type can refer to n2d_state_type_t
**
**  INPUT :
**      n2d_state_config_t
**          various parameters
**  RETURN:
**      n2d_error_t
**          error type
**
*/
n2d_error_t n2d_set(
    n2d_state_config_t* config)
{
    n2d_error_t  error = N2D_SUCCESS;
    n2d_user_hardware_t* hardware = N2D_NULL;
    n2d_error_t(*func)(n2d_user_hardware_t*, n2d_pointer) = N2D_NULL;

    gcmGETHARDWARE(hardware);

    if (N2D_NULL == config)
    {
        return N2D_INVALID_ARGUMENT;
    }

    N2D_ON_ERROR(gcGetStateConfigFunc(config->state,
        (n2d_get_state_type_t)N2D_ZERO, (n2d_pointer*)&func, N2D_TRUE));

    N2D_ON_ERROR(func(hardware, config));

on_error:
    /* Return status. */
    return error;

}

/*******************************************************************************
**
**  n2d_get
**
**  Configure various parameters,the parameter type can refer to n2d_get_state_type_t
**  the parameter type can refer to n2d_get_state_type_t
**
**  INPUT :
**      n2d_state_config_t
**          various parameters
**  RETURN:
**      n2d_error_t
**          error type
**
*/
n2d_error_t n2d_get(
    n2d_get_state_config_t* config)
{
    n2d_error_t  error = N2D_SUCCESS;
    n2d_user_hardware_t* hardware = N2D_NULL;
    n2d_error_t(*func)(n2d_user_hardware_t*, n2d_pointer) = N2D_NULL;

    gcmGETHARDWARE(hardware);

    if (N2D_NULL == config)
    {
        return N2D_INVALID_ARGUMENT;
    }

    N2D_ON_ERROR(gcGetStateConfigFunc((n2d_state_type_t)N2D_ZERO,
        config->state, (n2d_pointer*)&func, N2D_FALSE));

    N2D_ON_ERROR(func(hardware, config));

on_error:
    /* Return status. */
    return error;

}

/*******************************************************************************
**
**  n2d_delogo
**
**  Blur a specific area
**
**  INPUT:
**      n2d_buffer_t* src
**          buffer containing image information to be processed
**
**      n2d_rectangle_t logo_rect
**          target processing area
**
**  RETURN:
**      n2d_error_t
**          error type
**
*/
n2d_error_t  n2d_delogo(n2d_buffer_t* src, n2d_rectangle_t logo_rect)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_double_t scale_factor = 0.2;
    n2d_buffer_t buffer = {0};
    n2d_rectangle_t buffer_rect;

    buffer.width = (n2d_int32_t)(logo_rect.width * scale_factor);
    buffer.height = (n2d_int32_t)(logo_rect.height * scale_factor);
    buffer.format = src->format;
    buffer.orientation = N2D_0;
    buffer.tiling = N2D_LINEAR;
    buffer.tile_status_config = N2D_TSC_DISABLE;

    N2D_ON_ERROR(n2d_allocate(&buffer));

    buffer_rect.x = 0;
    buffer_rect.y = 0;
    buffer_rect.width = buffer.width;
    buffer_rect.height = buffer.height;

    N2D_ON_ERROR(n2d_filterblit(&buffer, &buffer_rect, N2D_NULL, src, &logo_rect, N2D_BLEND_NONE));

    N2D_ON_ERROR(n2d_filterblit(src, &logo_rect, N2D_NULL, &buffer, &buffer_rect, N2D_BLEND_NONE));

    N2D_ON_ERROR(n2d_commit());

    n2d_free(&buffer);

on_error:
    return error;
}

n2d_error_t _export_dmabuf(n2d_uintptr_t handle, n2d_uint32_t flag, n2d_uintptr_t* fd)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_ioctl_interface_t iface = {0};

    if (handle)
    {
        iface.core = g_Engine->currentCoreId;
        iface.command = N2D_KERNEL_COMMAND_EXPORT_VIDMEM;

        iface.u.command_export_vidmem.flags = flag;
        iface.u.command_export_vidmem.handle = handle;

        n2d_get_device_index(&iface.dev_id);

        /* Call the kernel. */
        N2D_ON_ERROR(n2d_user_os_ioctl(&iface));

        *fd = iface.u.command_export_vidmem.fd;
    }

on_error:
    return error;
}

/*******************************************************************************
**
**  n2d_export_dmabuf
**
**  Export dma buf fd
**
**  INPUT:
**      n2d_buffer_t* buf
**          target buffer need to be exported
**
**      n2d_uint32_t flag
**          fd file flag
**
**  OUTPUT:
**      n2d_export_memory_t* fd
**          data structure of fd. include fd, uv fd and ts fd.
**
**  RETURN:
**      n2d_error_t
**          error type
**
*/
n2d_error_t n2d_export_dma_buf(n2d_buffer_t* buf, n2d_uint32_t flag, n2d_export_memory_t* fd)
{
    n2d_error_t error = N2D_SUCCESS;

    N2D_ASSERT(buf != N2D_NULL);

    N2D_ON_ERROR(_export_dmabuf(buf->handle, flag, &fd->fd));
    N2D_ON_ERROR(_export_dmabuf(buf->uv_handle[0], flag, &fd->uv_fd[0]));
    N2D_ON_ERROR(_export_dmabuf(buf->uv_handle[1], flag, &fd->uv_fd[1]));
    N2D_ON_ERROR(_export_dmabuf(buf->tile_status_buffer.handle[0], flag, &fd->ts_fd[0]));
    N2D_ON_ERROR(_export_dmabuf(buf->tile_status_buffer.handle[1], flag, &fd->ts_fd[1]));
    N2D_ON_ERROR(_export_dmabuf(buf->tile_status_buffer.handle[2], flag, &fd->ts_fd[2]));

on_error:
    return error;
}

#ifdef N2D_SUPPORT_HISTOGRAM
static n2d_error_t _setCalcHistMode(
    n2d_buffer_t* src,
    n2d_int32_t dims,
    n2d_int32_t* channels,
    n2d_state_config_t* histogram)
{
    n2d_error_t error = N2D_SUCCESS;
    FormatInfo_t* srcFormatInfo = N2D_NULL;

    N2D_ON_ERROR(gcGetFormatInfo(src->format, &srcFormatInfo));

    /*only supprot RGBA(bpp=32), RGB(bpp=24) and GRAY8 calcHist at present*/
    if (src->format == N2D_GRAY8)
    {
        N2D_ASSERT(dims == 1 && *channels == 0);
        histogram->config.histogramCalc.mode = N2D_HIST_CALC_GRAY;
    }
    else if (srcFormatInfo->formatType == N2D_FORMARTTYPE_RGBA
        && (srcFormatInfo->bpp == 24 || srcFormatInfo->bpp == 32))
    {
        histogram->config.histogramCalc.mode = N2D_HIST_CALC_RGB;
    }
    else
    {
        N2D_ON_ERROR(N2D_NOT_SUPPORTED);
    }

on_error:
    return error;
}

static n2d_void _adjustOutputHistArray(
    n2d_buffer_format_t foramt,
    n2d_int32_t dims,
    n2d_int32_t* channels,
    n2d_float_t** ranges,
    n2d_uint32_t* histSize,
    n2d_uint32_t* calcHistArray,
    n2d_uint32_t* outputHistArray)
{
    n2d_uint32_t rangeValue = 0;
    n2d_uint32_t* bCalcHistArray = calcHistArray;
    n2d_uint32_t* gCalcHistArray = calcHistArray + *histSize;
    n2d_uint32_t* rCalcHistArray = calcHistArray + *histSize * 2;

    /*According dims, ranges and channels to adjust output hist array*/
    while (dims--)
    {
        if (foramt != N2D_GRAY8)
        {
            if (*channels == 0)
            {
                calcHistArray = bCalcHistArray;
            }
            else if (*channels == 1)
            {
                calcHistArray = gCalcHistArray;
            }
            else
            {
                calcHistArray = rCalcHistArray;
            }
        }

        rangeValue = (n2d_uint32_t)(*(*ranges + 1) - **ranges + 1);
        calcHistArray += (n2d_uint32_t)(**ranges);

        n2d_user_os_memory_copy(
            outputHistArray,
            calcHistArray,
            rangeValue * N2D_SIZEOF(n2d_uint32_t));

        if (dims > 0)
        {
            outputHistArray += rangeValue;
            ranges++;
            channels++;
        }
    }
}
#endif

/*******************************************************************************
**
**  n2d_calcHist
**
**  Calculation histogram
**
**  INPUT:
**      n2d_buffer_t* src
**          buffer containing image information to be processed
** 
**      n2d_int32_t* channels
**          the dims channel used to calculation
** 
**      n2d_int32_t  dims
**          the histogram dimension
**
**      n2d_int32_t* histSize
**          histogram bin size
**      
**      n2d_float_t** ranges
**           the histogram bin ranges in each dimension
** 
**  OUTPUT:
**      n2d_uint32_t* hist
**          output histogram array
**
**  RETURN:
**      n2d_error_t
**          error type
**          
*/
n2d_error_t n2d_calcHist(
    n2d_buffer_t* src, 
    n2d_int32_t* channels,
    n2d_uint32_t* hist,
    n2d_int32_t dims,
    n2d_uint32_t* histSize,
    n2d_float_t** ranges)
{
#ifdef N2D_SUPPORT_HISTOGRAM
    n2d_error_t error = N2D_SUCCESS;
    n2d_state_config_t histogram;
    n2d_get_state_config_t histArray = {N2D_GET_HISTOGRAM_ARRAY_SIZE, {0}};
    n2d_buffer_t dst = {0};
    n2d_uint32_t* calcHistArray = N2D_NULL;
    n2d_uint32_t* outputHistArray = hist;
    n2d_uint32_t index = 0;

    N2D_ASSERT(dims <= 3 && dims >= 0);
    while (dims--)
    {
        /*check the range of ranges and channels*/
        N2D_ASSERT((*(*ranges + 1) > **ranges) && **ranges >= 0
            && (n2d_uint32_t)(*(*ranges + 1) < *histSize));
        N2D_ASSERT(*channels >= 0 && *channels <= 2);

        if (dims > 0)
        {
            ranges++;
            channels++;
        }
        index++;
    }

    /*recovery the parameters*/
    ranges -= (index - 1);
    channels -= (index - 1);
    dims += (index + 1);

    dst.width = src->alignedw;
    dst.height = src->alignedh;
    dst.format = N2D_RGB888;
    dst.orientation = N2D_0;
    dst.tiling = N2D_LINEAR;
    dst.tile_status_config = N2D_TSC_DISABLE;
    dst.cacheMode = N2D_CACHE_128;

    N2D_ON_ERROR(n2d_allocate(&dst));

    memset(&histogram, 0x0, sizeof(n2d_state_config_t));
    histogram.state = N2D_SET_HISTOGRAM_CALC;
    histogram.config.histogramCalc.enable = N2D_TRUE;
    histogram.config.histogramCalc.memMode = N2D_PLANAR;
    histogram.config.histogramCalc.histSize = *histSize;

    N2D_ON_ERROR(_setCalcHistMode(src, dims, channels, &histogram));
    N2D_ON_ERROR(n2d_set(&histogram));
    N2D_ON_ERROR(n2d_blit(&dst, N2D_NULL, src, N2D_NULL, N2D_BLEND_NONE));
    N2D_ON_ERROR(n2d_commit());

    histArray.state = N2D_GET_HISTOGRAM_ARRAY_SIZE;
    n2d_get(&histArray);

    histArray.config.histogramArray.size = histArray.config.histogramArraySize;
    histArray.config.histogramArray.array = 
        (n2d_uint32_t*)malloc(histArray.config.histogramArray.size * sizeof(n2d_uint32_t));
    if (histArray.config.histogramArray.array)
    {
        memset(histArray.config.histogramArray.array, 
            0x0, 
            histArray.config.histogramArray.size * sizeof(n2d_uint32_t));
    }

    calcHistArray = histArray.config.histogramArray.array;
    histArray.state = N2D_GET_HISTOGRAM_ARRAY;
    N2D_ON_ERROR(n2d_get(&histArray));

    _adjustOutputHistArray(src->format, dims, channels, 
        ranges, histSize, calcHistArray, outputHistArray);

on_error:
    if (histArray.config.histogramArray.array != N2D_NULL)
    {
        free(histArray.config.histogramArray.array);
        histArray.config.histogramArray.array = N2D_NULL;
    }
    n2d_free(&dst);
    return error;
#else
    N2D_PRINT("Not support histogram calculation!!!\n");
    return N2D_NOT_SUPPORTED;
#endif
}

/*******************************************************************************
**
**  n2d_equalizeHist
**
**  Equalize histogram
**
**  INPUT:
**      n2d_buffer_t* src
**          buffer containing image information to be processed
**
**  OUTPUT:
**      n2d_buffer_t* dst
**          output result
**
**  RETURN:
**      n2d_error_t
**          error type
**
*/
n2d_error_t n2d_equalizeHist(n2d_buffer_t* src, n2d_buffer_t* dst)
{
#ifdef N2D_SUPPORT_HISTOGRAM
    n2d_error_t error = N2D_SUCCESS;
    n2d_state_config_t histogram;
    FormatInfo_t* srcFormatInfo = N2D_NULL;
    FormatInfo_t* dstFormatInfo = N2D_NULL;

    N2D_ON_ERROR(gcGetFormatInfo(src->format, &srcFormatInfo));
    N2D_ON_ERROR(gcGetFormatInfo(dst->format, &dstFormatInfo));

    if (srcFormatInfo->formatType == dstFormatInfo->formatType)
    {
        /*only supprot RGBA(bpp=32), RGB(bpp=24) and GRAY8 equalizeHist at present*/
        if (!((src->format == N2D_GRAY8 && dst->format == N2D_GRAY8)
            || (srcFormatInfo->formatType == N2D_FORMARTTYPE_RGBA 
                && (srcFormatInfo->bpp == 24 || srcFormatInfo->bpp == 32)
                && (dstFormatInfo->bpp == 24 || dstFormatInfo->bpp == 32))))
        {
            N2D_ON_ERROR(N2D_NOT_SUPPORTED);
        }
    }
    else
    {
        N2D_ON_ERROR(N2D_NOT_SUPPORTED);
    }

    histogram.state = N2D_SET_HISTOGRAM_EQUAL;
    histogram.config.histogramEqual.enable = N2D_TRUE;
    histogram.config.histogramEqual.mode = (dstFormatInfo->formatType == N2D_FORMARTTYPE_YUV) ?
        N2D_HIST_EQUAL_GRAY : N2D_HIST_EQUAL_RGB;
    histogram.config.histogramEqual.option = N2D_HIST_EQUAL_MAPPING_TABLE;

    N2D_ON_ERROR(n2d_set(&histogram));
    N2D_ON_ERROR(n2d_blit(dst, N2D_NULL, src, N2D_NULL, N2D_BLEND_NONE));

    histogram.config.histogramEqual.option = N2D_HIST_EQUAL_EQUALIZATION;

    N2D_ON_ERROR(n2d_set(&histogram));
    N2D_ON_ERROR(n2d_blit(dst, N2D_NULL, src, N2D_NULL, N2D_BLEND_NONE));
    N2D_ON_ERROR(n2d_commit());

on_error:
    return error;
#else
    N2D_PRINT("Not support histogram equalization!!!\n");
    return N2D_NOT_SUPPORTED;
#endif
}

n2d_error_t n2d_truncate(
    n2d_uint32_t* memory)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_user_hardware_t *hardware = N2D_NULL;
    n2d_uint32_t* begin;
    n2d_uint32_t* end;

    gcmGETHARDWARE(hardware);

    if (hardware->cmdLogical == N2D_NULL)
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);

    begin = (uint32_t*)hardware->cmdLogical;
    end = (uint32_t*)hardware->cmdLogical + (hardware->cmdCount - NUM_LINK_WORDS);

    if (memory < begin || memory > end)
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);

    hardware->cmdIndex = memory - begin;

on_error:
    return error;
}

n2d_error_t n2d_reserve(
    n2d_size_t size,
    n2d_uint32_t** memory)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_user_hardware_t *hardware = N2D_NULL;
    n2d_user_buffer_t *buffer = N2D_NULL;
    n2d_user_cmd_buf_t *cmd_buf = N2D_NULL;
    n2d_size_t reserved_words = 0;
    n2d_size_t available = 0;

    if (memory == N2D_NULL || !size)
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);

    *memory = N2D_NULL;

    gcmGETHARDWARE(hardware);

    buffer = &hardware->buffer;

    if (hardware->cmdLogical == N2D_NULL)
    {
        cmd_buf = buffer->command_buffer_tail;

        if (cmd_buf == N2D_NULL)
        {
            /* Grab a new command buffer. */
            N2D_ON_ERROR(gcGetCmdBuf(hardware,buffer));

            /* Get the new buffer. */
            cmd_buf = buffer->command_buffer_tail;
        }

        N2D_ASSERT(cmd_buf != N2D_NULL);

        N2D_ON_ERROR(n2d_get_max_reserved(&reserved_words));

        cmd_buf->last_reserve = (n2d_uintptr_t)cmd_buf->logical;
        cmd_buf->last_offset = 0;

        hardware->cmdLogical = (n2d_pointer)cmd_buf->last_reserve;
        hardware->cmdCount = reserved_words + NUM_LINK_WORDS;
        hardware->cmdIndex = 0;
    }

    N2D_ON_ERROR(n2d_get_available(&available));

    if (available < size)
    {
        if (!reserved_words)
            N2D_ON_ERROR(n2d_get_max_reserved(&reserved_words));
        if (reserved_words < size)
            N2D_ON_ERROR(N2D_INVALID_ARGUMENT);

        cmd_buf = buffer->command_buffer_tail;
        cmd_buf->offset = cmd_buf->last_offset + (hardware->cmdIndex + NUM_LINK_WORDS) * N2D_SIZEOF(n2d_uint32_t);
        cmd_buf->free = cmd_buf->bytes - buffer->total_reserved - cmd_buf->offset;
        N2D_ON_ERROR(gcCommitCmdBuf(hardware));
        N2D_ON_ERROR(gcCommitSignal(hardware));

        /* Grab a new command buffer. */
        N2D_ON_ERROR(gcGetCmdBuf(hardware, buffer));

        /* Get the new buffer. */
        cmd_buf = buffer->command_buffer_tail;

        cmd_buf->last_reserve = (n2d_uintptr_t)cmd_buf->logical;
        cmd_buf->last_offset = 0;

        hardware->cmdLogical = (n2d_pointer)cmd_buf->last_reserve;
        hardware->cmdCount = reserved_words + NUM_LINK_WORDS;
        hardware->cmdIndex = 0;
    }

    *memory = (n2d_uint32_t*)hardware->cmdLogical + hardware->cmdIndex;
    hardware->cmdIndex += size;

on_error:
    return error;
}

n2d_error_t n2d_get_max_reserved(
    n2d_size_t *size)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_user_hardware_t *hardware = N2D_NULL;
    n2d_user_buffer_t *buffer = N2D_NULL;

    if (size == N2D_NULL)
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);

    gcmGETHARDWARE(hardware);

    buffer = &hardware->buffer;

    *size = ((buffer->bytes - buffer->total_reserved) / N2D_SIZEOF(n2d_uint32_t)) - NUM_LINK_WORDS;

on_error:
    return error;
}

n2d_error_t n2d_get_available(
    n2d_size_t *size)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_user_hardware_t *hardware = N2D_NULL;

    if (size == N2D_NULL)
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);

    gcmGETHARDWARE(hardware);

    if (hardware->cmdLogical == N2D_NULL ||
	hardware->cmdIndex + NUM_LINK_WORDS >= hardware->cmdCount)
	    *size = 0;
    else
	    *size = hardware->cmdCount - hardware->cmdIndex - NUM_LINK_WORDS;

on_error:
    return error;
}

n2d_error_t n2d_flush(
    n2d_bool_t end)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_user_hardware_t *hardware = N2D_NULL;
    n2d_user_buffer_t *buffer = N2D_NULL;
    n2d_user_cmd_buf_t *cmd_buf;
    n2d_uint32_t render_end_words;
    n2d_uint32_t saved_cmdCount;
    n2d_uint32_t *memory;
    n2d_bool_t source_flush = N2D_TRUE;

    gcmGETHARDWARE(hardware);

    if (hardware->cmdLogical != N2D_NULL)
    {
        if (end)
        {
            N2D_ON_ERROR(gcGetRenderEndWords(hardware, source_flush, &render_end_words));
            N2D_ON_ERROR(n2d_reserve(render_end_words, &memory));
            hardware->cmdIndex -= render_end_words;
            saved_cmdCount = hardware->cmdCount;
            hardware->cmdCount = hardware->cmdIndex + render_end_words + NUM_LINK_WORDS;
            N2D_ON_ERROR(gcRenderEnd(hardware, source_flush));
            hardware->cmdCount = saved_cmdCount;
        }

        buffer = &hardware->buffer;
        cmd_buf = buffer->command_buffer_tail;
        cmd_buf->offset = cmd_buf->last_offset + (hardware->cmdIndex + NUM_LINK_WORDS) * N2D_SIZEOF(n2d_uint32_t);
        cmd_buf->free = cmd_buf->bytes - buffer->total_reserved - cmd_buf->offset;
        N2D_ON_ERROR(gcCommitCmdBuf(hardware));

        hardware->cmdIndex = cmd_buf->start_offset / N2D_SIZEOF(n2d_uint32_t);
    }

on_error:
    return error;
}

n2d_error_t n2d_wait(
    n2d_uint32_t wait)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_user_hardware_t *hardware = N2D_NULL;

    gcmGETHARDWARE(hardware);

    N2D_ON_ERROR(gcCommitSignal(hardware));
    N2D_ON_ERROR(gcWaitSignal(hardware, hardware->buffer.command_buffer_tail->stall_signal, wait));

on_error:
    return error;
}
