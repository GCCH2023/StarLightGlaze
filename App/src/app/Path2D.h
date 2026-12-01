#pragma once

#include "app/Layer.h"

#include <vector>

namespace app
{

// 2D 求值层的点与路径：点序列不再重复首点，闭合只由 closed 标记表达。
// 描边、命中、包围盒与叠加层都按同一份路径展开，闭合段由消费者的迭代器补上。
struct PathPoint
{
    float x = 0.0f;
    float y = 0.0f;
};

struct Path2D
{
    std::vector<PathPoint> points;
    // 真：最后一点回到首点，形成闭合轮廓；开放路径的端点不做圆角。
    bool closed = false;

    bool Empty() const noexcept { return points.empty(); }
    void Clear() noexcept
    {
        points.clear();
        closed = false;
    }
};

// 基础轮廓求值：只把形状参数折算成点序列与闭合标记，不施加任何修改器。
// 矩形与椭圆写成闭合路径，折线的闭合状态由 closed 参数给出。
void BuildShapeOutline(int tool, float startX, float startY, float endX, float endY,
                       bool constrain, const std::vector<VectorShape::CurvePoint>& points,
                       Path2D& path, float smoothness = 0.5f, bool closed = false);

// 圆角修改器：把路径的每个折角替换成与两条邻边相切的圆弧。
// 开放路径保留首尾端点，只圆中间的角；闭合路径圆所有角。
// 半径会按相邻短边限制，避免相邻圆角互相吃掉。radius <= 0 时原地返回。
void ApplyRoundCorners(Path2D& path, float radius);

// 2D 挤出：把路径两侧各挤出 radius，输出一组可并集填充的凸多边形。
// 每段路径生成一个矩形，每个顶点生成一个圆，开放路径两端自然得到圆帽；
// 闭合路径额外输出内部多边形，因此挤出结果是实心的。
// radius <= 0 或点数不足两个时结果为空。
void BuildExtrudedFill(const Path2D& path, float radius,
                       std::vector<std::vector<PathPoint>>& polygons);

} // namespace app
