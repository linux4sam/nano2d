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

#include"common.h"
#include"chip.h"
/*
 * 0x0 sheets
 */

struct ChipDataFuncs gChipDataFuncs;

static n2d_tiling_t fc_TILINGs[9] = {N2D_TILED_8X8_XMAJOR, N2D_TILED_8X4, N2D_TILED_4X8 , N2D_SUPER_TILED, 
                                      N2D_YMAJOR_SUPER_TILED , N2D_TILED_64X4 , N2D_TILED_32X4 , N2D_TILED , N2D_LINEAR};

static D4vFormat fc_formats[] =
{
    /* ARGB 16bpp */
    {N2D_RGBA4444,            "Y/Y N/N N/N Y/Y N/N N/N N/N N/N Y/Y"},
    /* ARGB 32bpp */
    {N2D_RGBA8888,            "Y/Y Y/Y Y/Y Y/Y Y/Y N/N N/N N/N Y/Y"}
};

static D4vFormat fc_caches[] =
{ /* best cacheMode: gcvCACHE_256   = 2 */
    /* ARGB 16bpp */
    {N2D_RGBA4444,            "2 2 2 2 2 2 2 2 2"},
    /* ARGB 32bpp */
    {N2D_RGBA8888,            "2 2 2 2 2 2 2 2 2"}
};

static n2d_tiling_t cmp_TILINGs[9] = {N2D_TILED_8X8_XMAJOR, N2D_TILED_8X4, N2D_TILED_4X8 , N2D_SUPER_TILED, 
                                      N2D_YMAJOR_SUPER_TILED , N2D_TILED_64X4 , N2D_TILED_32X4 , N2D_TILED , N2D_LINEAR};

static D4vFormat cmp_formats[] =
{
    /* ARGB 16bpp */
    {N2D_RGBA4444,            "Y/Y N/N N/N Y/Y N/N N/N N/N N/N Y/Y"},
    /* ARGB 32bpp */
    {N2D_RGBA8888,            "Y/Y Y/Y Y/Y Y/Y Y/Y N/N N/N N/N Y/Y"},
    /* YUV */
    {N2D_YUYV,                "Y/Y N/N N/N Y/Y N/N N/N N/N N/N Y/Y"},
    {N2D_UYVY,                "Y/Y N/N N/N Y/Y N/N N/N N/N N/N Y/Y"},
    {N2D_NV12,                "N/N N/N N/N N/N N/N Y/N N/N Y/N Y/N"},
    {N2D_NV21,                "N/N N/N N/N N/N N/N Y/N N/N Y/N Y/N"},
    {N2D_P010_MSB,            "N/N N/N N/N N/N N/N N/N Y/N Y/N Y/N"},
    {N2D_P010_LSB,            "N/N N/N N/N N/N N/N N/N Y/N Y/N Y/N"},
};

static D4vFormat cmp_caches[] =
{
    /* ARGB 16bpp */
    {N2D_RGBA4444,            "3 3 3 3 3 3 3 3 3"},
    /* ARGB 32bpp */
    {N2D_RGBA8888,            "3 3 3 3 3 3 3 3 3"},
    /* YUV */
    {N2D_YUYV,                "3 3 3 3 3 3 3 3 3"},
    {N2D_UYVY,                "3 3 3 3 3 3 3 3 3"},
    {N2D_NV12,                "3 3 3 3 3 3 3 3 3"},
    {N2D_NV21,                "3 3 3 3 3 3 3 3 3"},
    {N2D_P010_MSB,            "3 3 3 3 3 3 3 3 3"},
    {N2D_P010_LSB,            "3 3 3 3 3 3 3 3 3"}
};


static n2d_tiling_t dis_TILINGs[] = {N2D_TILED_8X8_XMAJOR, N2D_TILED_8X4, N2D_TILED_4X8 , N2D_SUPER_TILED ,
                                      N2D_YMAJOR_SUPER_TILED, N2D_TILED , N2D_LINEAR};

static D4vFormat dis_formats[] =
{
    /* ARGB 16bpp */
    {N2D_RGBA4444,          "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    /* ARGB 32bpp */
    {N2D_RGBA8888,          "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_RGB888_PLANAR,     "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    /* Alpha formats */
    {N2D_A8,                "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    /* Palettized formats */
    {N2D_INDEX1,            "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_INDEX8,            "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    /* YUV */
    {N2D_YUYV,              "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_UYVY,              "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_NV12,              "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_NV21,              "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_P010_MSB,          "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_P010_LSB,          "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_I010,              "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_YV12,              "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_NV16,              "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_NV16_10BIT,        "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"},
    {N2D_AYUV,              "Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y Y/Y"}
};

static D4vFormat dis_caches[] =
{
    /* ARGB 16bpp */
    {N2D_RGBA4444,          "3 3 3 3 3 3 3"},
    /* ARGB 32bpp */
    {N2D_RGBA8888,          "3 3 3 3 3 3 3"},
    {N2D_RGB888_PLANAR,     "3 3 3 3 3 3 3"},
    /* Alpha formats */
    {N2D_A8,                "3 3 3 3 3 3 3"},
    /* Palettized formats */
    {N2D_INDEX1,            "3 3 3 3 3 3 3"},
    {N2D_INDEX8,            "3 3 3 3 3 3 3"},
    /* YUV */
    {N2D_YUYV,              "3 3 3 3 3 3 3"},
    {N2D_UYVY,              "3 3 3 3 3 3 3"},
    {N2D_NV12,              "3 3 3 3 3 3 3"},
    {N2D_NV21,              "3 3 3 3 3 3 3"},
    {N2D_P010_MSB,          "3 3 3 3 3 3 3"},
    {N2D_P010_LSB,          "3 3 3 3 3 3 3"},
    {N2D_I010,              "3 3 3 3 3 3 3"},
    {N2D_YV12,              "3 3 3 3 3 3 3"},
    {N2D_NV16,              "3 3 3 3 3 3 3"},
    {N2D_NV16_10BIT,        "3 3 3 3 3 3 3"},
    {N2D_AYUV,              "3 3 3 3 3 3 3"}
};

D4vSheet D4vSheets[] ={
    {
        "FAST_CLEAR", N2D_TSC_DEC_COMPRESSED,

        N2D_COUNTOF(fc_TILINGs), fc_TILINGs,
        N2D_COUNTOF(fc_formats), fc_formats,
        N2D_COUNTOF(fc_caches),  fc_caches
    },
    {
        "DEC_COMPRESSED", N2D_TSC_DEC_COMPRESSED,

        N2D_COUNTOF(cmp_TILINGs), cmp_TILINGs,
        N2D_COUNTOF(cmp_formats), cmp_formats,
        N2D_COUNTOF(cmp_caches), cmp_caches,
    },
    {
        "TSC_DISABLE", N2D_TSC_DISABLE,

        N2D_COUNTOF(dis_TILINGs), dis_TILINGs,
        N2D_COUNTOF(dis_formats), dis_formats,
        N2D_COUNTOF(dis_caches), dis_caches,
    }
};


/*
 * DEC400 Func
 */

static n2d_bool_t IsNotSuppotD4vFormatSheetById(D4vSheet* d4v, n2d_int_t formatId, n2d_int_t tileId, n2d_bool_t isInput)
{
    const n2d_int_t io_len = 4; /* Y/N_ */
    n2d_int_t offset = isInput ? 0 : 2; /* 1 is '/' */

    return d4v->formats[formatId].supports[tileId*io_len + offset] == 'N';
}


static n2d_bool_t IsNotSuppotD4vFormatSheet(D4vSheet* d4v, Comb* comb, n2d_bool_t isInput)
{
    n2d_int_t i = 0;
    n2d_int_t format_offset;
    n2d_int_t tileId = 0;

    for(i = 0; i < d4v->TILINGs_count; i++)
    {
        if(d4v->TILINGs[i] == comb->tiling)
        {
            tileId = i;
            break;
        }
    }

    if (i == d4v->TILINGs_count)
    {
        return N2D_TRUE;
    }
    else
    {/* support format sheet */
        n2d_int_t io_offset = isInput ? 0 : 2; /* 1 is '/' */
        format_offset = 4; /* Y/N_ */

        for(i=0;i<d4v->formats_count;i++)
        {
            D4vFormat* f = &d4v->formats[i];
            if(f->format == comb->format)
                if(f->supports[tileId*format_offset + io_offset] == 'N')
                    return N2D_TRUE;
        }
    }

    {/* support cache sheet */
        format_offset = 2; /* 7_ */

        for(i=0;i<d4v->caches_count;i++)
        {
            D4vFormat* f = &d4v->caches[i];
            if(f->format == comb->format)
            {
                n2d_int_t support_caches = f->supports[tileId*format_offset] - '0';
                n2d_int_t alignCache = comb->CacheMode == 0 ? 1 : comb->CacheMode << 1; /* 0->1 */
                return !(alignCache & support_caches);
            }
        }
    }

    return N2D_TRUE;
}



/* Compare two strings. */
n2d_error_t gcStrCmp(
    IN n2d_const_string String1,
    IN n2d_const_string String2
    )
{
    int result;
    n2d_error_t error = N2D_SUCCESS;

#if 0
    /* Verify the arguments. */
    gcmVERIFY_ARGUMENT(String1 != N2D_NULL);
    gcmVERIFY_ARGUMENT(String2 != N2D_NULL);
#endif
    /* Perform a compare. */
    result = strcmp(String1, String2);

    /* Determine the status. */
    error = (result == 0) ? N2D_SUCCESS : N2D_INVALID_ARGUMENT;

    return error;
}

static n2d_error_t _swizzleFormat(
    IN  n2d_buffer_format_t inFormat,
    OUT n2d_buffer_format_t *outFormat
    )
{
    n2d_error_t error;
    FormatInfo_t *FormatInfo = N2D_NULL;

    N2D_ON_ERROR(gcGetFormatInfo(inFormat, &FormatInfo));

    if (FormatInfo->formatType == N2D_FORMARTTYPE_RGBA)
    {
        if (FormatInfo->bpp == FormatInfo->plane_bpp[0])
        {
            *outFormat = FormatInfo->bpp == 16 ? N2D_RGBA4444 : N2D_RGBA8888;
        }
        else
        {
            *outFormat = N2D_RGB888_PLANAR;
        }
    }
    else
    {
        *outFormat = inFormat;
    }
    
    return N2D_SUCCESS;

on_error:
    return error;
}

n2d_bool_t gcIsNotSuppotFromFormatSheet_gc620_0x214(
    n2d_string SheetName,
    n2d_buffer_format_t Format,
    n2d_tiling_t Tiling,
    n2d_cache_mode_t CacheMode,
    n2d_bool_t IsInput
    )
{
    n2d_int_t i;
    D4vSheet* d4v = {0};
    Comb comb;
    
    if (Tiling == N2D_SUPER_TILED && !IsInput)
    {
        return N2D_TRUE;
    }

    /* Support all tile mode When DEC400 disabled */
    if (gcStrCmp(SheetName, "TSC_DISABLE") == N2D_SUCCESS)
    {
        return N2D_FALSE;
    }

    for (i = 0; i < N2D_COUNTOF(D4vSheets); i++)
    {
        d4v = &D4vSheets[i];
        if(gcStrCmp(d4v->name, SheetName) == N2D_SUCCESS)
        {
            break;
        }
    }

    if(i == N2D_COUNTOF(D4vSheets))
    {
        return N2D_TRUE;
    }

    if (N2D_IS_ERROR(_swizzleFormat(Format, &comb.format)))
    {
        return N2D_TRUE;
    }

    comb.tiling = Tiling;
    comb.CacheMode = CacheMode;
    comb.tsc = d4v->tsc;

    return IsNotSuppotD4vFormatSheet(d4v, &comb, IsInput);
}

n2d_error_t gcInitChipSpecificData()
{
    gChipDataFuncs.gcIsNotSuppotFromFormatSheet = gcIsNotSuppotFromFormatSheet_gc620_0x214;

    return N2D_SUCCESS;
}

n2d_bool_t gcIsNotSuppotFromFormatSheet(n2d_string SheetName,n2d_buffer_format_t Format,n2d_tiling_t Tiling,n2d_cache_mode_t CacheMode,n2d_bool_t IsInput)
{
    n2d_bool_t status = N2D_TRUE;

    if(gChipDataFuncs.gcIsNotSuppotFromFormatSheet)
    {
        status = gChipDataFuncs.gcIsNotSuppotFromFormatSheet(SheetName,Format,Tiling,CacheMode,IsInput);
    }

    /*temporary for not support*/
    return status;
}