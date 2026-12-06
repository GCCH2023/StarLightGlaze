#pragma once

#include "core/TaskSystem.h"
#include "paint/BitmapLayer.h"

namespace paint
{

// 画布尺寸变化时旧内容在新画布中的落位，水平与垂直各三档。
enum class CanvasAnchor
{
    TopLeft = 0,
    TopCenter,
    TopRight,
    CenterLeft,
    Center,
    CenterRight,
    BottomLeft,
    BottomCenter,
    BottomRight,
};

// 双线性重采样到新尺寸，颜色按 alpha 预乘后再插值，避免透明边缘发黑。
// 尺寸相同时直接整幅复制；分配失败返回 false，out 保持原样。
bool ResampleLayer(const BitmapLayer& source, int width, int height, BitmapLayer& out,
                   const core::CancellationToken& token = {},
                   const core::TaskProgressCallback& progress = {});

// 按锚点把旧内容放进新尺寸画布，多出来的区域保持透明；超出新画布的部分被裁掉。
bool ResizeCanvasLayer(const BitmapLayer& source, int width, int height, CanvasAnchor anchor,
                       BitmapLayer& out, const core::CancellationToken& token = {},
                       const core::TaskProgressCallback& progress = {});

// 从 source 的 (left, top) 开始截取 width×height 的一块；越界部分填透明。
bool CropLayer(const BitmapLayer& source, int left, int top, int width, int height,
               BitmapLayer& out, const core::CancellationToken& token = {},
               const core::TaskProgressCallback& progress = {});

// 以下变换均重新分配像素，成功返回 true。
bool RotateLayer90(const BitmapLayer& source, bool clockwise, BitmapLayer& out,
                   const core::CancellationToken& token = {},
                   const core::TaskProgressCallback& progress = {});
bool RotateLayer180(const BitmapLayer& source, BitmapLayer& out,
                    const core::CancellationToken& token = {},
                    const core::TaskProgressCallback& progress = {});
bool FlipLayerHorizontal(const BitmapLayer& source, BitmapLayer& out,
                         const core::CancellationToken& token = {},
                         const core::TaskProgressCallback& progress = {});
bool FlipLayerVertical(const BitmapLayer& source, BitmapLayer& out,
                       const core::CancellationToken& token = {},
                       const core::TaskProgressCallback& progress = {});

} // namespace paint
