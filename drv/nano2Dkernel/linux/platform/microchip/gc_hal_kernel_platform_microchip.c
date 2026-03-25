/****************************************************************************
*
*    The MIT License (MIT)
*
*    Copyright (c) 2012 - 2022 Vivante Corporation
*
*    Permission is hereby granted, free of charge, to any person obtaining a
*    copy of this software and associated documentation files (the "Software"),
*    to deal in the Software without restriction, including without limitation
*    the rights to use, copy, modify, merge, publish, distribute, sublicense,
*    and/or sell copies of the Software, and to permit persons to whom the
*    Software is furnished to do so, subject to the following conditions:
*
*    The above copyright notice and this permission notice shall be included in
*    all copies or substantial portions of the Software.
*
*    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
*    IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
*    FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
*    AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
*    LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
*    FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
*    DEALINGS IN THE SOFTWARE.
*
*****************************************************************************
*
*    The GPL License (GPL)
*
*    Copyright (C) 2012 - 2022 Vivante Corporation
*
*    This program is free software; you can redistribute it and/or
*    modify it under the terms of the GNU General Public License
*    as published by the Free Software Foundation; either version 2
*    of the License, or (at your option) any later version.
*
*    This program is distributed in the hope that it will be useful,
*    but WITHOUT ANY WARRANTY; without even the implied warranty of
*    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*    GNU General Public License for more details.
*
*    You should have received a copy of the GNU General Public License
*    along with this program; if not, write to the Free Software Foundation,
*    Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
*
*****************************************************************************
*
*    Note: This software is released under dual MIT and GPL licenses. A
*    recipient may use this file under the terms of either the MIT license or
*    GPL License. If you wish to use only one license not the other, you can
*    indicate your decision by deleting one of the above license notices in your
*    version of this file.
*
*****************************************************************************/
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/clk.h>
#include <linux/clk-provider.h>

#include "nano2D_kernel_platform.h"

struct n2d_linux_priv {
    struct clk *clk_bus;
    struct clk *clk_core;
};

n2d_error_t
_adjust_param(n2d_linux_platform_t *Platform, n2d_linux_module_parameters_t *Args);

n2d_error_t
_get_gpu_physical(n2d_linux_platform_t * Platform, n2d_uint64_t CPUPhysical,
                n2d_uint64_t *GPUPhysical);

n2d_error_t
_set_power(n2d_linux_platform_t *Platform, n2d_int32_t GPU, n2d_bool_t Enable);

static n2d_error_t
_setClock(n2d_linux_platform_t *Platform, n2d_int32_t GPU, n2d_bool_t Enable);

static n2d_error_t
_getPower(n2d_linux_platform_t *Platform);

static n2d_error_t
_putPower(n2d_linux_platform_t *Platform);

static struct n2d_linux_operations default_ops =
{
    .adjust_param = _adjust_param,
    .getPower = _getPower,
    .putPower = _putPower,
    .set_power = _set_power,
    .setClock = _setClock,
};

static n2d_linux_platform_t default_platform =
{
    .name = __FILE__,
    .ops = &default_ops,
};

n2d_error_t
_adjust_param(n2d_linux_platform_t *Platform, n2d_linux_module_parameters_t *Args)
{
    struct resource *res = NULL;
    struct platform_device *pdev = Platform->device;
    int irqLine = platform_get_irq(pdev, 0);

    if (irqLine >= 0)
        printk("nano2d irq number is %d.\n", irqLine);
    if (irqLine < 0) {
        printk("get nano2d irq resource error\n");
        irqLine = platform_get_irq(pdev, 0);
        printk("get nano2d irq number is %d\n", irqLine);
        if (irqLine < 0)
            return N2D_OUT_OF_RESOURCES;
    }

    Args->irq_line[0] = irqLine;

    res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
    if (res) {
        Args->register_bases[0] = (n2d_uint64_t)res->start;
        Args->register_sizes[0] = (n2d_uint64_t)resource_size(res);
    } else {
        printk("no memory resource 0\n");
        return N2D_OUT_OF_RESOURCES;
    }
    Args->registerAPB = 0x0;

    return N2D_SUCCESS;
}

n2d_error_t
_set_power(n2d_linux_platform_t *Platform, n2d_int32_t GPU, n2d_bool_t Enable)
{
    /*
     * TODO: Need customer to implement.
     */
    return N2D_SUCCESS;
}

static n2d_error_t
_getPower(n2d_linux_platform_t *Platform)
{
    struct platform_device *pdev = Platform->device;
    struct n2d_linux_priv *priv;

    priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
    if (!priv)
        return N2D_OUT_OF_MEMORY;

    Platform->priv = priv;

    priv->clk_bus = devm_clk_get(&pdev->dev, "bus");
    if (IS_ERR(priv->clk_bus)) {
        printk("nano2d can't get \"bus\" clock\n");
        return N2D_OUT_OF_RESOURCES;
    }

    priv->clk_core = devm_clk_get(&pdev->dev, "core");
    if (IS_ERR(priv->clk_core)) {
        printk("nano2d can't get \"core\" clock\n");
        return N2D_OUT_OF_RESOURCES;
    }

    return N2D_SUCCESS;
}

static n2d_error_t
_putPower(n2d_linux_platform_t *Platform)
{
    return N2D_SUCCESS;
}

static n2d_error_t
_setClock(n2d_linux_platform_t *Platform, n2d_int32_t GPU, n2d_bool_t Enable)
{
    struct platform_device *pdev = Platform->device;
    struct n2d_linux_priv *priv = Platform->priv;

    (void)GPU;

    if (Enable) {
        int ret;

        ret = clk_prepare_enable(priv->clk_bus);
        if (ret)
            return N2D_GENERIC_IO;

        ret = clk_prepare_enable(priv->clk_core);
        if (ret) {
            clk_disable_unprepare(priv->clk_bus);
            return N2D_GENERIC_IO;
        }
    } else {
        clk_disable_unprepare(priv->clk_core);
        clk_disable_unprepare(priv->clk_bus);
    }

    return N2D_SUCCESS;
}

static struct platform_device *default_dev;

static const struct of_device_id n2d_dev_match[] = {
    {
        .compatible = "vivante,gc"
    },
    { },
};

n2d_int32_t n2d_kernel_platform_init(struct platform_driver *pdrv,
            n2d_linux_platform_t **platform)
{
    pdrv->driver.of_match_table = n2d_dev_match;
    *platform = &default_platform;

    return 0;
}

n2d_int32_t n2d_kernel_platform_terminate(n2d_linux_platform_t *platform)
{
    if (default_dev) {
        platform_device_unregister(default_dev);
        default_dev = NULL;
    }

    return 0;
}

void
n2d_kernel_os_query_operations(
    n2d_linux_operations_t **ops)
{
    *ops = &default_ops;
}
