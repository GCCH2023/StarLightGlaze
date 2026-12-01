#include "paint/SelectionMask.h"

#include <algorithm>
#include <cmath>
#include <new>

namespace paint
{

bool SelectionMask::Reset(int width, int height)
{
    if (width <= 0 || height <= 0)
    {
        return false;
    }

    // 先分配成功再交换：失败时原有选区不受影响。
    std::vector<uint8_t> pixels;
    try
    {
        pixels.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);
    }
    catch (const std::bad_alloc&)
    {
        return false;
    }
    m_pixels.swap(pixels);
    m_width = width;
    m_height = height;
    m_empty = true;
    m_bounds = {};
    return true;
}

void SelectionMask::Clear()
{
    std::fill(m_pixels.begin(), m_pixels.end(), uint8_t{ 0 });
    m_empty = true;
    m_bounds = {};
}

bool SelectionMask::SelectAll()
{
    if (m_width <= 0 || m_height <= 0)
    {
        return false;
    }
    std::fill(m_pixels.begin(), m_pixels.end(), uint8_t{ 255 });
    m_empty = false;
    m_bounds = { 0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height) };
    return true;
}

bool SelectionMask::CopyFrom(const SelectionMask& source)
{
    if (source.m_width <= 0 || source.m_height <= 0)
    {
        return false;
    }
    if (m_width != source.m_width || m_height != source.m_height)
    {
        if (!Reset(source.m_width, source.m_height))
        {
            return false;
        }
    }
    m_pixels = source.m_pixels;
    m_empty = source.m_empty;
    m_bounds = source.m_bounds;
    return true;
}

bool SelectionMask::SameAs(const SelectionMask& other) const
{
    if (m_width != other.m_width || m_height != other.m_height)
    {
        return false;
    }
    if (m_empty && other.m_empty)
    {
        return true;
    }
    return m_pixels == other.m_pixels;
}

uint8_t SelectionMask::At(int x, int y) const noexcept
{
    if (x < 0 || y < 0 || x >= m_width || y >= m_height)
    {
        return 0;
    }
    return m_pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width) +
                    static_cast<std::size_t>(x)];
}

float SelectionMask::CoverageAt(int x, int y) const noexcept
{
    return static_cast<float>(At(x, y)) / 255.0f;
}

void SelectionMask::FillRect(int left, int top, int right, int bottom, uint8_t value)
{
    left = std::clamp(left, 0, m_width);
    right = std::clamp(right, 0, m_width);
    top = std::clamp(top, 0, m_height);
    bottom = std::clamp(bottom, 0, m_height);
    if (right <= left || bottom <= top)
    {
        return;
    }
    for (int y = top; y < bottom; ++y)
    {
        std::fill(m_pixels.begin() + static_cast<std::ptrdiff_t>(y) * m_width + left,
                  m_pixels.begin() + static_cast<std::ptrdiff_t>(y) * m_width + right, value);
    }
    UpdateBounds();
}

void SelectionMask::FillPolygon(const SelectionPoint* points, std::size_t count)
{
    if (points == nullptr || count < 3 || m_width <= 0 || m_height <= 0)
    {
        return;
    }

    struct Edge
    {
        float x0;
        float y0;
        float x1;
        float y1;
    };
    std::vector<Edge> edges;
    edges.reserve(count);
    float minX = points[0].x;
    float maxX = points[0].x;
    float minY = points[0].y;
    float maxY = points[0].y;
    for (std::size_t i = 0; i < count; ++i)
    {
        const SelectionPoint& a = points[i];
        const SelectionPoint& b = points[(i + 1) % count];
        minX = std::min(minX, a.x);
        maxX = std::max(maxX, a.x);
        minY = std::min(minY, a.y);
        maxY = std::max(maxY, a.y);
        // 水平边不参与扫描线求交，加入只会产生重复交点。
        if (a.y != b.y)
        {
            edges.push_back({ a.x, a.y, b.x, b.y });
        }
    }
    if (edges.empty())
    {
        return;
    }

    const int left = std::clamp(static_cast<int>(std::floor(minX)), 0, m_width);
    const int right = std::clamp(static_cast<int>(std::ceil(maxX)), 0, m_width);
    const int top = std::clamp(static_cast<int>(std::floor(minY)), 0, m_height);
    const int bottom = std::clamp(static_cast<int>(std::ceil(maxY)), 0, m_height);
    if (right <= left || bottom <= top)
    {
        return;
    }

    // 每条子扫描线能贡献 0..255 的覆盖度，4 条平均后仍是 0..255。
    constexpr int kSubSamples = 4;
    std::vector<uint16_t> coverage(static_cast<std::size_t>(right - left), 0);
    std::vector<float> crossings;
    crossings.reserve(edges.size());

    for (int y = top; y < bottom; ++y)
    {
        std::fill(coverage.begin(), coverage.end(), uint16_t{ 0 });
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
            for (std::size_t i = 0; i + 1 < crossings.size(); i += 2)
            {
                const float spanStart = crossings[i];
                const float spanEnd = crossings[i + 1];
                if (spanEnd <= spanStart)
                {
                    continue;
                }
                const int first = std::max(left, static_cast<int>(std::floor(spanStart)));
                const int last = std::min(right, static_cast<int>(std::ceil(spanEnd)));
                for (int x = first; x < last; ++x)
                {
                    const float overlap = std::min(spanEnd, static_cast<float>(x + 1)) -
                                          std::max(spanStart, static_cast<float>(x));
                    if (overlap > 0.0f)
                    {
                        coverage[static_cast<std::size_t>(x - left)] +=
                            static_cast<uint16_t>(std::lround(std::clamp(overlap, 0.0f, 1.0f) *
                                                              255.0f));
                    }
                }
            }
        }

        uint8_t* row = &m_pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width)];
        for (int x = left; x < right; ++x)
        {
            const uint16_t sum = coverage[static_cast<std::size_t>(x - left)];
            if (sum == 0)
            {
                continue;
            }
            const uint8_t value =
                static_cast<uint8_t>(std::min<int>(255, (static_cast<int>(sum) +
                                                         kSubSamples / 2) /
                                                        kSubSamples));
            if (value > row[x])
            {
                row[x] = value;
            }
        }
    }
    UpdateBounds();
}

void SelectionMask::Invert()
{
    if (m_width <= 0 || m_height <= 0)
    {
        return;
    }
    for (uint8_t& value : m_pixels)
    {
        value = static_cast<uint8_t>(255 - value);
    }
    UpdateBounds();
}

bool SelectionMask::UnionWith(const SelectionMask& source)
{
    if (m_width != source.m_width || m_height != source.m_height)
    {
        return false;
    }
    for (std::size_t i = 0; i < m_pixels.size(); ++i)
    {
        m_pixels[i] = std::max(m_pixels[i], source.m_pixels[i]);
    }
    UpdateBounds();
    return true;
}

bool SelectionMask::Subtract(const SelectionMask& source)
{
    if (m_width != source.m_width || m_height != source.m_height)
    {
        return false;
    }
    for (std::size_t i = 0; i < m_pixels.size(); ++i)
    {
        const int kept = static_cast<int>(m_pixels[i]) *
                         (255 - static_cast<int>(source.m_pixels[i]));
        m_pixels[i] = static_cast<uint8_t>((kept + 127) / 255);
    }
    UpdateBounds();
    return true;
}

void SelectionMask::UpdateBounds()
{
    int left = m_width;
    int top = m_height;
    int right = 0;
    int bottom = 0;
    for (int y = 0; y < m_height; ++y)
    {
        const uint8_t* row =
            &m_pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width)];
        for (int x = 0; x < m_width; ++x)
        {
            if (row[x] == 0)
            {
                continue;
            }
            left = std::min(left, x);
            top = std::min(top, y);
            right = std::max(right, x + 1);
            bottom = std::max(bottom, y + 1);
        }
    }
    if (right <= left || bottom <= top)
    {
        m_empty = true;
        m_bounds = {};
        return;
    }
    m_empty = false;
    m_bounds = { static_cast<float>(left), static_cast<float>(top),
                 static_cast<float>(right), static_cast<float>(bottom) };
}

void BuildSelectionOutline(const SelectionMask& mask, std::vector<SelectionSpan>& horizontal,
                           std::vector<SelectionSpan>& vertical)
{
    horizontal.clear();
    vertical.clear();
    const int width = mask.Width();
    const int height = mask.Height();
    if (width <= 0 || height <= 0 || mask.Empty())
    {
        return;
    }

    const uint8_t* pixels = mask.Pixels();
    const auto selected = [pixels, width, height](int x, int y)
    {
        if (x < 0 || y < 0 || x >= width || y >= height)
        {
            return false;
        }
        return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                      static_cast<std::size_t>(x)] >= 128;
    };

    // 水平边：上下两个像素的选中状态不同；相邻格边合并成一段。
    for (int y = 0; y <= height; ++y)
    {
        int runStart = -1;
        for (int x = 0; x <= width; ++x)
        {
            const bool edge = x < width && selected(x, y - 1) != selected(x, y);
            if (edge && runStart < 0)
            {
                runStart = x;
            }
            else if (!edge && runStart >= 0)
            {
                horizontal.push_back({ y, runStart, x });
                runStart = -1;
            }
        }
    }

    // 竖直边：左右两个像素的选中状态不同。
    for (int x = 0; x <= width; ++x)
    {
        int runStart = -1;
        for (int y = 0; y <= height; ++y)
        {
            const bool edge = y < height && selected(x - 1, y) != selected(x, y);
            if (edge && runStart < 0)
            {
                runStart = y;
            }
            else if (!edge && runStart >= 0)
            {
                vertical.push_back({ x, runStart, y });
                runStart = -1;
            }
        }
    }
}

} // namespace paint
