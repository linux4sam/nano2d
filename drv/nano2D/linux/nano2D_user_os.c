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

#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <unistd.h>
#include "stdarg.h"

#include "nano2D.h"
#include "nano2D_types.h"
#include "shared/nano2D_dispatch.h"
#include "nano2D_user_os.h"
#include "nano2D_user_linux.h"
#include "nano2D_user_hardware.h"

n2d_error_t
n2d_user_os_allocate(
    n2d_uint32_t size,
    n2d_pointer *memory)
{
    n2d_error_t error;

    /* Check the argument. */
    if ((size == 0) || (memory == N2D_NULL))
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    /* Allocate the memory. */
    *memory = malloc(size);

    if (*memory == N2D_NULL)
    {
        N2D_ON_ERROR(N2D_OUT_OF_MEMORY);
    }

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

n2d_error_t
n2d_user_os_free(
    n2d_pointer memory)
{
    n2d_error_t error;

    /* Check the argument. */
    if (memory == N2D_NULL)
    {
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    }

    /* Free the memory. */
    free(memory);

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

void
n2d_user_os_memory_fill(
    n2d_pointer memory,
    n2d_uint8_t filler,
    n2d_uint32_t bytes)
{
    /* Fill the memory. */
    if ((memory != N2D_NULL) && (bytes != 0))
    {
        memset(memory, filler, bytes);
    }
}

void
n2d_user_os_memory_copy(
    n2d_pointer dst,
    n2d_pointer src,
    n2d_uint32_t size)
{
    /* Copy the memory. */
    if ((N2D_NULL != dst) && (N2D_NULL != src) && (size > 0))
    {
        memcpy(dst, src, size);
    }
}

n2d_float_t
n2d_user_os_math_sine(
    n2d_float_t x)
{
    return sinf(x);
}

void
n2d_user_os_trace(
    char *format,
    ...)
{
    static char buffer[256];
    va_list args;
    va_start(args, format);

    vsnprintf(buffer, 255, format, args);;
    buffer[255] = 0;

    printf("%s", buffer);
    fflush(stdout);
}

n2d_error_t
n2d_user_os_ioctl(
    n2d_ioctl_interface_t *Data)
{
    static int device = 0;
    static unsigned int length;
	n2d_uint32_t tryCount;
    static n2d_pointer mapped;

    n2d_error_t error;
    n2d_ioctl_interface_t *iface = Data;

    if (device == 0)
    {
        for (tryCount = 0; tryCount < 3; tryCount++)
		{
			device = open("/dev/nano2d", O_RDWR);
			/* Sleep for a while when second and later tries. */
			if (device == -1)
			{
				device = 0;
				/* End of retry */
                if (tryCount == 2)
				{
				    N2D_ON_ERROR(N2D_GENERIC_IO);
				}
				usleep(1000000);
				N2D_PRINT("[    %d] Failed to open device: No such file or directory, Try again...\n", tryCount+1);
				
			}
            else
			{
				mapped = mmap(NULL, length, PROT_READ | PROT_WRITE, MAP_SHARED, device, 0);

                if (mapped == NULL)
                {
                    close(device);
                    device = 0;

                    N2D_ON_ERROR(N2D_GENERIC_IO);
                }
				break;
			} 
        }
	}
    /* Close is handled separately to avoid that when the device is not 0, the garbage collection mechanism of the OS causes
     the kernel driver close to be called when the program exits, which may cause the close call twice */
    if(iface->command == N2D_KERNEL_COMMAND_CLOSE)
    {
        close(device);
        device = 0;
        /* Success. */
        return N2D_SUCCESS;
    }

    iface->error   = N2D_SUCCESS;

    if (ioctl(device, N2D_IOCTL, iface) < 0)
    {
        N2D_ON_ERROR(N2D_GENERIC_IO);
    }

    /* Signal waiting timeout is normal */
    if(iface->error != N2D_TIMEOUT)
        N2D_ON_ERROR(iface->error);
    /* There will be a timeout error code only comamnd is waiting for the signal. */
    else if(iface->error == N2D_TIMEOUT && iface->command != N2D_KERNEL_COMMAND_USER_SIGNAL)
        N2D_ON_ERROR(N2D_INVALID_ARGUMENT);
    else
        return N2D_TIMEOUT;

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;
}

/* Create a signal. */
n2d_error_t
n2d_user_os_signal_create(
    IN n2d_user_hardware_t       *Hardware,
    IN n2d_bool_t           ManualReset,
    OUT n2d_pointer          *Signal
    )
{

    n2d_error_t error;
    n2d_ioctl_interface_t iface = {0};

    /* Verify the arguments. */
    gcmVERIFY_ARGUMENT(Signal != N2D_NULL);

    /* Initialize the gcsHAL_INTERFACE structure. */
    iface.command     = N2D_KERNEL_COMMAND_USER_SIGNAL;
    iface.core        = Hardware->coreIndex;
    iface.u.command_user_signal.command = N2D_USER_SIGNAL_CREATE;
    iface.u.command_user_signal.manual_reset = ManualReset;

    /* Call kernel driver. */
    N2D_ON_ERROR(n2d_user_os_ioctl(&iface));

    *Signal = (n2d_pointer)(n2d_uintptr_t) iface.u.command_user_signal.handle;

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;

};

/* Destroy a signal. */
n2d_error_t
n2d_user_os_signal_destroy(
    IN n2d_user_hardware_t   *Hardware,
    IN n2d_pointer       Signal
    )
{
    n2d_error_t error;
    n2d_ioctl_interface_t iface = {0};

    /* Verify the arguments. */
    gcmVERIFY_ARGUMENT(Signal != N2D_NULL);

    /* Initialize the gcsHAL_INTERFACE structure. */
    iface.command     = N2D_KERNEL_COMMAND_USER_SIGNAL;
    iface.core        = Hardware->coreIndex;
    iface.u.command_user_signal.command = N2D_USER_SIGNAL_DESTROY;
    iface.u.command_user_signal.handle = (n2d_int32_t)(n2d_uintptr_t)Signal;

    /* Call kernel driver. */
    N2D_ON_ERROR(n2d_user_os_ioctl(&iface));

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;

};

/* Signal a signal. */
n2d_error_t
n2d_user_os_signal_signal(
    IN n2d_user_hardware_t *Hardware,
    IN n2d_pointer Signal,
    IN n2d_bool_t State
    )
{
    n2d_error_t error;
    n2d_ioctl_interface_t iface = {0};

    /* Verify the arguments. */
    gcmVERIFY_ARGUMENT(Signal != N2D_NULL);


    /* Initialize the gcsHAL_INTERFACE structure. */
    iface.command     = N2D_KERNEL_COMMAND_USER_SIGNAL;
    iface.core        = Hardware->coreIndex;
    iface.u.command_user_signal.command = N2D_USER_SIGNAL_SIGNAL;
    iface.u.command_user_signal.handle = (n2d_int32_t)(n2d_uintptr_t)Signal;
    iface.u.command_user_signal.state = State;

    /* Call kernel driver. */
    N2D_ON_ERROR(n2d_user_os_ioctl(&iface));

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;

};

/* Wait for a signal. */
n2d_error_t
n2d_user_os_signal_wait(
    IN n2d_user_hardware_t   *Hardware,
    IN n2d_pointer       Signal,
    IN n2d_uint32_t     Wait
    )
{

    n2d_error_t error;
    n2d_ioctl_interface_t iface = {0};

    /* Verify the arguments. */
    gcmVERIFY_ARGUMENT(Signal != N2D_NULL);

    /* Initialize the gcsHAL_INTERFACE structure. */
    iface.command     = N2D_KERNEL_COMMAND_USER_SIGNAL;
    iface.core        = Hardware->coreIndex;
    iface.u.command_user_signal.command = N2D_USER_SIGNAL_WAIT;
    iface.u.command_user_signal.handle = (n2d_int32_t)(n2d_uintptr_t)Signal;
    iface.u.command_user_signal.wait = Wait;

    /* Call kernel driver. */
    N2D_ON_ERROR(n2d_user_os_ioctl(&iface));

    if(iface.error == N2D_TIMEOUT)
        N2D_ON_ERROR(N2D_TIMEOUT);

    /* Success. */
    return N2D_SUCCESS;

on_error:
    return error;

};

n2d_uint64_t n2d_user_os_get_ticks(
    IN n2d_void)
{
    struct timeval tv;
    gettimeofday(&tv, 0);
    return (tv.tv_sec * 1000) + (tv.tv_usec / 1000);
}

n2d_error_t n2d_user_os_strcpy(
    IN n2d_string dst,
    IN n2d_uint32_t dstSize,
    IN n2d_const_string src)
{
    n2d_error_t error = N2D_SUCCESS;

    /* Don't overflow the dst buffer. */
    strncpy(dst, src, dstSize - 1);

    /* Put this there in case the strncpy overflows. */
    dst[dstSize - 1] = '\0';

    return error;
}

n2d_error_t n2d_user_os_strcat(
    IN n2d_string dst,
    IN n2d_uint32_t dstSize,
    IN n2d_const_string src)
{
    n2d_error_t error = N2D_SUCCESS;
    n2d_uint32_t n;

    /* Find the end of the dst. */
    n = (n2d_uint32_t)strlen(dst);

    if (n + 1 < dstSize)
    {
        /* Append the string but don't overflow the dst buffer. */
        strncpy(dst + n, src, dstSize - n - 1);

        /* Put this there in case the strncpy overflows. */
        dst[dstSize - 1] = '\0';

        /* Success. */
        return error;
    }
    else
    {
        /* Failure */
        return N2D_OUT_OF_MEMORY;
    }
}

/* Get environment variable value. */
n2d_error_t n2d_user_os_get_env(
    IN n2d_const_string varName,
    OUT n2d_string* value)
{
    n2d_error_t error = N2D_SUCCESS;

    *value = getenv(varName);

    return error;
}

/* Set environment variable value. */
n2d_error_t n2d_user_os_set_env(
    IN n2d_const_string varName,
    IN n2d_string value)
{
    n2d_error_t error = N2D_SUCCESS;

    N2D_ASSERT(setenv(varName, value, 1) == 0);

    return error;
}