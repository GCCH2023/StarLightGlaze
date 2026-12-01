#pragma once

#include "gfx/Types.h"

#include <vector>

namespace paint
{

class BitmapLayer;
class SelectionMask;

// 多边形填充的顶点，图层局部坐标。
struct FillPoint
{
    float x = 0.0f;
    float y = 0.0f;
};

// 把若干多边形按并集填充到目标图层：每个像素取各多边形覆盖度的最大值，
// 因此相邻的矩形与圆可以拼成一条带子而不会在接缝处叠加变深。
// 每条像素行取 4 条子扫描线做抗锯齿；颜色按 source-over 合成，
// opacity 与选区覆盖率一起调制最终 alpha。坐标按图层局部坐标解释。
void FillPolygonUnion(BitmapLayer& target, const std::vector<std::vector<FillPoint>>& polygons,
                      const gfx::Color& color, float opacity,
                      const SelectionMask* selection = nullptr);

} // namespace paint
