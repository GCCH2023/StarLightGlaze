#pragma once

#include "gfx/Types.h"
#include "paint/BitmapLayer.h"

namespace paint
{

// 渐变形状：直线沿拖动方向推进，径向按到起点的距离推进。
enum class GradientShape
{
    Linear = 0,
    Radial = 1,
};

// 前景色到透明的渐变。start 是着色起点，end 决定方向与长度：
// 线性在起点一侧保持满色、在终点一侧变透明；径向以起点为圆心、拖动长度为半径。
struct GradientSpec
{
    GradientShape shape = GradientShape::Linear;
    gfx::Color color{ 0.0f, 0.0f, 0.0f, 1.0f };
    float startX = 0.0f;
    float startY = 0.0f;
    float endX = 0.0f;
    float endY = 0.0f;
};

// 把渐变按 source-over 叠到图层像素上，返回覆盖的像素范围（右下开区间，已夹到图层内）。
// 起止点重合时什么也不画，返回空矩形。selection 非空时按覆盖率衰减落色。
gfx::Rect DrawGradient(BitmapLayer& layer, const GradientSpec& spec,
                       const SelectionMask* selection = nullptr);

// 拖动预览的增量结果：bounds 是新一帧渐变实际覆盖的范围（落笔时据此取补丁），
// rewrittenPixels 是本次真正重写的像素数，供自检确认拖动一小步没有整幅重算。
struct GradientPreviewResult
{
    gfx::Rect bounds;
    int rewrittenPixels = 0;
};

// 预览的一帧：layer 的当前内容必须是 backup 叠加 preview 这一帧渐变的结果。
// 新帧与旧帧结果相同的像素直接跳过——两帧都落在满色区时颜色相同，两帧都在
// 半径外时都不改；只有渐变带和两端的边界像素需要从 backup 重建后重新合成。
// 颜色或形状变化时满色区也要重算，避免留下上一帧的颜色。
GradientPreviewResult UpdateGradientPreview(BitmapLayer& layer, const BitmapLayer& backup,
                                            const GradientSpec& preview,
                                            const GradientSpec& current,
                                            const SelectionMask* selection = nullptr);

} // namespace paint
