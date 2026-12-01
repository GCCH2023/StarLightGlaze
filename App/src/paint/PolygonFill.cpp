#include "paint/PolygonFill.h"

#include "paint/BitmapLayer.h"
#include "paint/SelectionMask.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace paint
{
namespace
{

struct Edge
{
    float x0;
    float y0;
    float x1;
    float y1;
};

// 把一条多边形的 4 条子扫描线覆盖率并进整块 coverage，已有内容取最大值。
void RasterizePolygon(const std::vector<FillPoint>& polygon, int left, int top, int right,
                      int bottom, int coverageWidth, std::vector<uint8_t>& coverage)
{
    if (polygon.size() < 3)
    {
        return;
    }

    std::vector<Edge> edges;
    edges.reserve(polygon.size());
    float minX = polygon[0].x;
    float maxX = polygon[0].x;
    float minY = polygon[0].y;
    float maxY = polygon[0].y;
    for (size_t index = 0; index < polygon.size(); ++index)
    {
        const FillPoint& a = polygon[index];
        const FillPoint& b = polygon[(index + 1) % polygon.size()];
        minX = std::min(minX, a.x);
        maxX = std::max(maxX, a.x);
        minY = std::min(minY, a.y);
        maxY = std::max(maxY, a.y);
        if (a.y != b.y)
        {
            edges.push_back({ a.x, a.y, b.x, b.y });
        }
    }
    if (edges.empty())
    {
        return;
    }

    const int polygonLeft = std::clamp(static_cast<int>(std::floor(minX)), left, right);
    const int polygonRight = std::clamp(static_cast<int>(std::ceil(maxX)), left, right);
    const int polygonTop = std::clamp(static_cast<int>(std::floor(minY)), top, bottom);
    const int polygonBottom = std::clamp(static_cast<int>(std::ceil(maxY)), top, bottom);
    if (polygonRight <= polygonLeft || polygonBottom <= polygonTop)
    {
        return;
    }

    constexpr int kSubSamples = 4;
    std::vector<uint16_t> rowCoverage(static_cast<size_t>(coverageWidth), 0);
    std::vector<float> crossings;
    crossings.reserve(edges.size());

    for (int y = polygonTop; y < polygonBottom; ++y)
    {
        // 行缓冲以整块 coverage 的左边界为原点，这里换成相对下标再清。
        std::fill(rowCoverage.begin() + (polygonLeft - left),
                  rowCoverage.begin() + (polygonRight - left), uint16_t{ 0 });
        for (int sub = 0; sub < kSubSamples; ++sub)
        {
            const float scanY = static_cast<float>(y) +
                                (static_cast<float>(sub) + 0.5f) /
                                    static_cast<float>(kSubSamples);
            crossings.clear();
            for (const Edge& edge : edges)
            {
                const float lowY = std::min(edge.y0, edge.y1);
                const float highY = std::max(edge.y0, edge.y1);
                if (scanY < lowY || scanY >= highY)
                {
                    continue;
                }
                const float t = (scanY - edge.y0) / (edge.y1 - edge.y0);
                crossings.push_back(edge.x0 + t * (edge.x1 - edge.x0));
            }
            if (crossings.size() < 2)
            {
                continue;
            }
            std::sort(crossings.begin(), crossings.end());
            for (size_t index = 0; index + 1 < crossings.size(); index += 2)
            {
                const float spanStart = crossings[index];
                const float spanEnd = crossings[index + 1];
                if (spanEnd <= spanStart)
                {
                    continue;
                }
                const int first =
                    std::max(polygonLeft, static_cast<int>(std::floor(spanStart)));
                const int last = std::min(polygonRight, static_cast<int>(std::ceil(spanEnd)));
                for (int x = first; x < last; ++x)
                {
                    const float overlap = std::min(spanEnd, static_cast<float>(x + 1)) -
                                          std::max(spanStart, static_cast<float>(x));
                    if (overlap > 0.0f)
                    {
                        rowCoverage[static_cast<size_t>(x - left)] +=
                            static_cast<uint16_t>(std::lround(
                                std::clamp(overlap, 0.0f, 1.0f) * 255.0f));
                    }
                }
            }
        }

        for (int x = polygonLeft; x < polygonRight; ++x)
        {
            const uint16_t sum = rowCoverage[static_cast<size_t>(x - left)];
            if (sum == 0)
            {
                continue;
            }
            const uint8_t value = static_cast<uint8_t>(
                std::min<int>(255, (static_cast<int>(sum) + kSubSamples / 2) / kSubSamples));
            const size_t offset =
                static_cast<size_t>(y - top) * static_cast<size_t>(coverageWidth) +
                static_cast<size_t>(x - left);
            coverage[offset] = std::max(coverage[offset], value);
        }
    }
}

} // namespace

void FillPolygonUnion(BitmapLayer& target, const std::vector<std::vector<FillPoint>>& polygons,
                      const gfx::Color& color, float opacity, const SelectionMask* selection)
{
    if (target.Width() <= 0 || target.Height() <= 0 || polygons.empty())
    {
        return;
    }
    const float baseAlpha =
        std::clamp(opacity, 0.0f, 1.0f) * std::clamp(color.a, 0.0f, 1.0f);
    if (baseAlpha <= 0.0f)
    {
        return;
    }

    float minX = std::numeric_limits<float>::max();
    float minY = std::numeric_limits<float>::max();
    float maxX = std::numeric_limits<float>::lowest();
    float maxY = std::numeric_limits<float>::lowest();
    bool any = false;
    for (const std::vector<FillPoint>& polygon : polygons)
    {
        if (polygon.size() < 3)
        {
            continue;
        }
        any = true;
        for (const FillPoint& point : polygon)
        {
            minX = std::min(minX, point.x);
            minY = std::min(minY, point.y);
            maxX = std::max(maxX, point.x);
            maxY = std::max(maxY, point.y);
        }
    }
    if (!any)
    {
        return;
    }

    const int left = std::clamp(static_cast<int>(std::floor(minX)), 0, target.Width());
    const int top = std::clamp(static_cast<int>(std::floor(minY)), 0, target.Height());
    const int right = std::clamp(static_cast<int>(std::ceil(maxX)), 0, target.Width());
    const int bottom = std::clamp(static_cast<int>(std::ceil(maxY)), 0, target.Height());
    if (right <= left || bottom <= top)
    {
        return;
    }

    const int coverageWidth = right - left;
    const int coverageHeight = bottom - top;
    std::vector<uint8_t> coverage(
        static_cast<size_t>(coverageWidth) * static_cast<size_t>(coverageHeight), 0);
    for (const std::vector<FillPoint>& polygon : polygons)
    {
        RasterizePolygon(polygon, left, top, right, bottom, coverageWidth, coverage);
    }

    const float source[3] = {
        std::clamp(color.r, 0.0f, 1.0f),
        std::clamp(color.g, 0.0f, 1.0f),
        std::clamp(color.b, 0.0f, 1.0f),
    };
    uint8_t* pixels = target.WritablePixels();
    const uint32_t rowPitch = target.RowPitch();
    for (int y = top; y < bottom; ++y)
    {
        uint8_t* row = pixels + static_cast<size_t>(y) * static_cast<size_t>(rowPitch);
        for (int x = left; x < right; ++x)
        {
            const size_t offset =
                static_cast<size_t>(y - top) * static_cast<size_t>(coverageWidth) +
                static_cast<size_t>(x - left);
            const uint8_t covered = coverage[offset];
            if (covered == 0)
            {
                continue;
            }
            float a = static_cast<float>(covered) / 255.0f * baseAlpha;
            if (selection != nullptr)
            {
                a *= selection->CoverageAt(x, y);
            }
            if (a <= 0.0f)
            {
                continue;
            }

            uint8_t* pixel = row + static_cast<size_t>(x) * 4;
            const float destinationAlpha = static_cast<float>(pixel[3]) / 255.0f;
            const float outAlpha = a + destinationAlpha * (1.0f - a);
            if (outAlpha <= 0.0001f)
            {
                continue;
            }
            for (int channel = 0; channel < 3; ++channel)
            {
                const float destination = static_cast<float>(pixel[channel]) / 255.0f;
                const float blended =
                    (source[channel] * a + destination * destinationAlpha * (1.0f - a)) /
                    outAlpha;
                pixel[channel] = static_cast<uint8_t>(
                    std::lround(std::clamp(blended, 0.0f, 1.0f) * 255.0f));
            }
            pixel[3] = static_cast<uint8_t>(std::lround(outAlpha * 255.0f));
        }
    }
    target.MarkDirtyArea(left, top, right, bottom);
}

} // namespace paint
