#include "app/Path2D.h"

#include "app/AppMetrics.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace app
{
namespace
{

constexpr float kPi = 3.14159265f;
constexpr float kTau = kPi * 2.0f;
// 圆弧按整圆 96 段的密度采样，与椭圆轮廓保持一致。
constexpr int kArcSegmentsPerTurn = 96;

// 把一个折角替换成切线段与圆弧：入口切点在 incoming 边上，出口切点在 outgoing 边上。
// 两条边太短、接近共线或完全折返时不做圆角，直接保留尖角。
void AppendRoundedCorner(const PathPoint& previous, const PathPoint& corner,
                         const PathPoint& next, float radius, std::vector<PathPoint>& out)
{
    const float inX = corner.x - previous.x;
    const float inY = corner.y - previous.y;
    const float outX = next.x - corner.x;
    const float outY = next.y - corner.y;
    const float inLength = std::hypot(inX, inY);
    const float outLength = std::hypot(outX, outY);
    if (inLength < 1e-4f || outLength < 1e-4f)
    {
        out.push_back(corner);
        return;
    }

    // 角内两条射线的方向：从顶点分别指向前后两点。
    const float ux = -inX / inLength;
    const float uy = -inY / inLength;
    const float vx = outX / outLength;
    const float vy = outY / outLength;
    const float cosAngle = std::clamp(ux * vx + uy * vy, -1.0f, 1.0f);
    // 接近直线（180°）与接近折返（0°）都没有可用的内切圆，保持尖角。
    if (cosAngle < -0.99999f || cosAngle > 0.9999f)
    {
        out.push_back(corner);
        return;
    }
    const float angle = std::acos(cosAngle);
    const float tanHalf = std::tan(angle * 0.5f);
    if (tanHalf < 1e-4f)
    {
        out.push_back(corner);
        return;
    }

    // 切点离顶点的距离；最多吃掉每条邻边的一半，相邻圆角才不会交叠。
    const float tangent = std::min(radius / tanHalf, 0.5f * std::min(inLength, outLength));
    if (tangent < 1e-4f)
    {
        out.push_back(corner);
        return;
    }
    const float effectiveRadius = tangent * tanHalf;

    // 圆心在角平分线上；单位平分线由两条射线相加得到。
    const float bisectorX = ux + vx;
    const float bisectorY = uy + vy;
    const float bisectorLength = std::hypot(bisectorX, bisectorY);
    if (bisectorLength < 1e-4f)
    {
        out.push_back(corner);
        return;
    }
    const float centerDistance = effectiveRadius / std::sin(angle * 0.5f);
    const float centerX = corner.x + bisectorX / bisectorLength * centerDistance;
    const float centerY = corner.y + bisectorY / bisectorLength * centerDistance;

    const float startX = corner.x + ux * tangent;
    const float startY = corner.y + uy * tangent;
    const float endX = corner.x + vx * tangent;
    const float endY = corner.y + vy * tangent;

    // 从入口切点转到出口切点：扫过的角度就是外角 π - 内角。
    const float startAngle = std::atan2(startY - centerY, startX - centerX);
    const float endAngle = std::atan2(endY - centerY, endX - centerX);
    const float delta = std::atan2(std::sin(endAngle - startAngle), std::cos(endAngle - startAngle));
    const int steps = std::clamp(
        static_cast<int>(std::ceil(std::abs(delta) / kTau * kArcSegmentsPerTurn)), 2,
        kArcSegmentsPerTurn);

    out.push_back({ startX, startY });
    for (int step = 1; step <= steps; ++step)
    {
        const float angleAt = startAngle + delta * static_cast<float>(step) /
                                                 static_cast<float>(steps);
        out.push_back({ centerX + effectiveRadius * std::cos(angleAt),
                        centerY + effectiveRadius * std::sin(angleAt) });
    }
}

} // namespace

void BuildShapeOutline(int tool, float startX, float startY, float endX, float endY,
                       bool constrain, const std::vector<VectorShape::CurvePoint>& points,
                       Path2D& path, float smoothness, bool closed)
{
    path.Clear();
    if (tool == kToolPolyline)
    {
        if (points.size() < 2)
        {
            return;
        }
        path.points.reserve(points.size());
        for (const VectorShape::CurvePoint& point : points)
        {
            path.points.push_back({ point.x, point.y });
        }
        path.closed = closed;
        return;
    }
    if (tool == kToolCurve)
    {
        if (points.size() < 2)
        {
            return;
        }
        path.points.push_back({ points.front().x, points.front().y });
        for (size_t index = 1; index < points.size(); ++index)
        {
            const VectorShape::CurvePoint& from = points[index - 1];
            const VectorShape::CurvePoint& to = points[index];
            const float c1x = from.handleX;
            const float c1y = from.handleY;
            // 入切线取相邻锚点出切线的镜像：切线控制的是"弯向哪边"，两侧对称。
            const float c2x = 2.0f * to.x - to.handleX;
            const float c2y = 2.0f * to.y - to.handleY;
            const float hull = std::hypot(c1x - from.x, c1y - from.y) +
                               std::hypot(c2x - c1x, c2y - c1y) +
                               std::hypot(to.x - c2x, to.y - c2y) +
                               std::hypot(to.x - from.x, to.y - from.y);
            const float density = 0.5f + std::clamp(smoothness, 0.0f, 1.0f);
            const int steps = std::clamp(static_cast<int>(std::ceil(hull / 3.0f * density)), 8,
                                         480);
            for (int step = 1; step <= steps; ++step)
            {
                const float t = static_cast<float>(step) / static_cast<float>(steps);
                const float u = 1.0f - t;
                const float x = u * u * u * from.x + 3.0f * u * u * t * c1x +
                                3.0f * u * t * t * c2x + t * t * t * to.x;
                const float y = u * u * u * from.y + 3.0f * u * u * t * c1y +
                                3.0f * u * t * t * c2y + t * t * t * to.y;
                path.points.push_back({ x, y });
            }
        }
        return;
    }
    if (tool == kToolLine)
    {
        if (constrain)
        {
            const float dx = endX - startX;
            const float dy = endY - startY;
            const float length = std::sqrt(dx * dx + dy * dy);
            if (length > 0.001f)
            {
                const float step = kPi * 0.25f;
                const float angle = std::round(std::atan2(dy, dx) / step) * step;
                endX = startX + std::cos(angle) * length;
                endY = startY + std::sin(angle) * length;
            }
        }
        path.points.push_back({ startX, startY });
        path.points.push_back({ endX, endY });
        return;
    }

    if (tool == kToolRect)
    {
        if (constrain)
        {
            const float side = std::max(std::abs(endX - startX), std::abs(endY - startY));
            endX = startX + (endX >= startX ? side : -side);
            endY = startY + (endY >= startY ? side : -side);
        }
        const float left = std::min(startX, endX);
        const float top = std::min(startY, endY);
        const float right = std::max(startX, endX);
        const float bottom = std::max(startY, endY);
        path.points.push_back({ left, top });
        path.points.push_back({ right, top });
        path.points.push_back({ right, bottom });
        path.points.push_back({ left, bottom });
        path.closed = true;
        return;
    }

    float rx = std::abs(endX - startX) * 0.5f;
    float ry = std::abs(endY - startY) * 0.5f;
    if (constrain)
    {
        const float radius = std::max(rx, ry);
        rx = radius;
        ry = radius;
    }
    const float centerX = (startX + endX) * 0.5f;
    const float centerY = (startY + endY) * 0.5f;
    constexpr int kSegments = 96;
    path.points.reserve(kSegments);
    for (int index = 0; index < kSegments; ++index)
    {
        const float angle = kTau * static_cast<float>(index) / static_cast<float>(kSegments);
        path.points.push_back({ centerX + rx * std::cos(angle), centerY + ry * std::sin(angle) });
    }
    path.closed = true;
}

void ApplyRoundCorners(Path2D& path, float radius)
{
    if (!(radius > 0.0f) || path.points.size() < 3)
    {
        return;
    }
    const std::vector<PathPoint> source = path.points;
    const size_t count = source.size();
    std::vector<PathPoint> rounded;
    rounded.reserve(count * 5);
    if (!path.closed)
    {
        // 开放折线：首尾是端点而不是折角，保持原样。
        rounded.push_back(source.front());
        for (size_t index = 1; index + 1 < count; ++index)
        {
            AppendRoundedCorner(source[index - 1], source[index], source[index + 1], radius,
                                rounded);
        }
        rounded.push_back(source.back());
    }
    else
    {
        // 闭合轮廓每个顶点都是折角，首尾的直线段由 closed 标记补出。
        for (size_t index = 0; index < count; ++index)
        {
            const size_t previous = (index + count - 1) % count;
            const size_t next = (index + 1) % count;
            AppendRoundedCorner(source[previous], source[index], source[next], radius, rounded);
        }
    }
    path.points = std::move(rounded);
}

void BuildExtrudedFill(const Path2D& path, float radius,
                       std::vector<std::vector<PathPoint>>& polygons)
{
    polygons.clear();
    if (!(radius > 0.0f) || path.points.size() < 2)
    {
        return;
    }

    // 圆用正多边形近似；半径越大分段越多，小半径也不至于变成明显的棱角。
    const auto appendCircle = [radius](const PathPoint& center, std::vector<PathPoint>& out)
    {
        const int segments =
            std::clamp(static_cast<int>(std::ceil(radius * 2.0f)), 12, 64);
        out.reserve(out.size() + static_cast<size_t>(segments));
        for (int index = 0; index < segments; ++index)
        {
            const float angle =
                kTau * static_cast<float>(index) / static_cast<float>(segments);
            out.push_back({ center.x + radius * std::cos(angle),
                            center.y + radius * std::sin(angle) });
        }
    };

    // 闭合路径先铺内部：顶点圆与边矩形再向外扩一圈，合起来就是实心轮廓。
    if (path.closed && path.points.size() >= 3)
    {
        polygons.push_back(path.points);
    }

    const size_t count = path.points.size();
    const size_t segmentCount = path.closed ? count : count - 1;
    for (size_t index = 0; index < segmentCount; ++index)
    {
        const PathPoint& from = path.points[index];
        const PathPoint& to = path.points[(index + 1) % count];
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float length = std::hypot(dx, dy);
        if (length < 1e-4f)
        {
            continue;
        }
        const float normalX = -dy / length * radius;
        const float normalY = dx / length * radius;
        std::vector<PathPoint> quad;
        quad.reserve(4);
        quad.push_back({ from.x + normalX, from.y + normalY });
        quad.push_back({ to.x + normalX, to.y + normalY });
        quad.push_back({ to.x - normalX, to.y - normalY });
        quad.push_back({ from.x - normalX, from.y - normalY });
        polygons.push_back(std::move(quad));
    }

    // 每个顶点补一个圆：开放路径得到圆帽，折角与闭合路径得到圆角连接。
    for (const PathPoint& point : path.points)
    {
        std::vector<PathPoint> circle;
        appendCircle(point, circle);
        polygons.push_back(std::move(circle));
    }
}

} // namespace app
