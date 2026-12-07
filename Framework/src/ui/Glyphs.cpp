#include "ui/Glyphs.h"

#include "gfx/UiRenderer.h"

#include <algorithm>
#include <cmath>

namespace ui
{
namespace
{

// 图标按 20×20 的设计网格描述；绘制时统一缩放到 bounds 的短边。
class IconPen
{
public:
    IconPen(gfx::UiRenderer& renderer, const gfx::Rect& bounds, float scale,
            const gfx::Color& color)
        : m_renderer(renderer)
        , m_color(color)
    {
        const float size = std::min(bounds.Width(), bounds.Height());
        m_unit = size / 20.0f;
        m_left = bounds.left + (bounds.Width() - size) * 0.5f;
        m_top = bounds.top + (bounds.Height() - size) * 0.5f;
        // 线宽至少 1 DIP，缩小时不会糊成一片。
        m_stroke = std::max(1.55f * m_unit, scale);
    }

    // 圆头线段。width 为设计网格单位，省略时用统一线宽。
    void Stroke(float x0, float y0, float x1, float y1) const
    {
        Stroke(x0, y0, x1, y1, m_stroke / m_unit);
    }

    void Stroke(float x0, float y0, float x1, float y1, float width) const
    {
        const float ax = X(x0);
        const float ay = Y(y0);
        const float bx = X(x1);
        const float by = Y(y1);
        const float dx = bx - ax;
        const float dy = by - ay;
        const float length = std::sqrt(dx * dx + dy * dy);
        const float half = width * m_unit * 0.5f;
        if (length <= 0.001f)
        {
            Disc(x0, y0, width * 0.5f);
            return;
        }
        const float centerX = (ax + bx) * 0.5f;
        const float centerY = (ay + by) * 0.5f;
        const gfx::Rect rect{ centerX - length * 0.5f - half, centerY - half,
                              centerX + length * 0.5f + half, centerY + half };
        m_renderer.FillRotatedRoundRect(rect, std::atan2(dy, dx), half, m_color);
    }

    void Disc(float cx, float cy, float radius) const
    {
        const float pixels = radius * m_unit;
        m_renderer.FillRoundedRect(
            { X(cx) - pixels, Y(cy) - pixels, X(cx) + pixels, Y(cy) + pixels }, pixels, m_color);
    }

    void Outline(float x0, float y0, float x1, float y1, float radius) const
    {
        m_renderer.StrokeRoundedRect(Box(x0, y0, x1, y1), radius * m_unit, m_stroke, m_color);
    }

    // 斜置圆角矩形描边，用于橡皮一类的倾斜外形。
    void SlantedOutline(float cx, float cy, float halfLong, float halfShort, float angle,
                        float radius) const
    {
        const float hx = halfLong * m_unit;
        const float hy = halfShort * m_unit;
        m_renderer.StrokeRotatedRoundRect(
            { X(cx) - hx, Y(cy) - hy, X(cx) + hx, Y(cy) + hy }, angle, radius * m_unit,
            m_stroke, m_color);
    }

    void Fill(float x0, float y0, float x1, float y1, float radius, const gfx::Color& color) const
    {
        m_renderer.FillRoundedRect(Box(x0, y0, x1, y1), radius * m_unit, color);
    }

    // 沿线段交替画短划，从起点开始总能画出一段，转角处不会缺一小截。
    void Dashed(float x0, float y0, float x1, float y1, float dash, float gap) const
    {
        const float dx = x1 - x0;
        const float dy = y1 - y0;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length <= 0.0f)
        {
            return;
        }
        const float ux = dx / length;
        const float uy = dy / length;
        for (float start = 0.0f; start < length; start += dash + gap)
        {
            const float end = std::min(start + dash, length);
            Stroke(x0 + ux * start, y0 + uy * start, x0 + ux * end, y0 + uy * end);
        }
    }

    void DashedRect(float x0, float y0, float x1, float y1) const
    {
        Dashed(x0, y0, x1, y0, 2.4f, 1.8f);
        Dashed(x1, y0, x1, y1, 2.4f, 1.8f);
        Dashed(x1, y1, x0, y1, 2.4f, 1.8f);
        Dashed(x0, y1, x0, y0, 2.4f, 1.8f);
    }

    // 用短线段拼出椭圆圆环，36 段在 20 像素内已经看不出折角。
    void EllipseRing(float cx, float cy, float rx, float ry, int segments) const
    {
        constexpr float kTau = 6.2831853f;
        float prevX = cx + rx;
        float prevY = cy;
        for (int index = 1; index <= segments; ++index)
        {
            const float angle = kTau * static_cast<float>(index) / static_cast<float>(segments);
            const float x = cx + rx * std::cos(angle);
            const float y = cy + ry * std::sin(angle);
            Stroke(prevX, prevY, x, y);
            prevX = x;
            prevY = y;
        }
    }

    const gfx::Color& Color() const { return m_color; }

private:
    float X(float x) const { return m_left + x * m_unit; }
    float Y(float y) const { return m_top + y * m_unit; }
    gfx::Rect Box(float x0, float y0, float x1, float y1) const
    {
        return { X(x0), Y(y0), X(x1), Y(y1) };
    }

    gfx::UiRenderer& m_renderer;
    gfx::Color m_color;
    float m_unit = 1.0f;
    float m_left = 0.0f;
    float m_top = 0.0f;
    float m_stroke = 1.0f;
};

void DrawPen(const IconPen& pen)
{
    // 细笔杆接宽笔箍，笔毛再逐段收细到笔尖，靠粗细变化画出笔的形。
    pen.Stroke(16.2f, 2.6f, 11.0f, 8.0f, 1.6f);
    pen.Stroke(11.2f, 8.3f, 9.5f, 10.0f, 3.6f);
    pen.Stroke(9.5f, 10.0f, 7.0f, 12.5f, 4.6f);
    pen.Stroke(7.0f, 12.5f, 5.0f, 14.5f, 2.6f);
    pen.Disc(4.5f, 15.0f, 0.8f);
}

void DrawChiselBlock(const IconPen& pen)
{
    constexpr float kAngle = -0.6109f; // -35°
    const float dx = std::cos(kAngle);
    const float dy = std::sin(kAngle);
    pen.SlantedOutline(10.2f, 10.2f, 6.0f, 3.4f, kAngle, 1.4f);
    // 分隔线沿短边方向，把橡皮头与外壳分开。
    const float centerX = 10.2f + 2.0f * dx;
    const float centerY = 10.2f + 2.0f * dy;
    pen.Stroke(centerX + 3.3f * dy, centerY - 3.3f * dx, centerX - 3.3f * dy,
               centerY + 3.3f * dx, 1.5f);
}

void DrawDashedFrame(const IconPen& pen)
{
    pen.DashedRect(3.4f, 3.4f, 16.6f, 16.6f);
}

void DrawLoop(const IconPen& pen)
{
    pen.EllipseRing(9.8f, 8.4f, 5.6f, 4.4f, 36);
    pen.Stroke(13.4f, 11.7f, 14.3f, 15.0f, 1.6f);
    pen.Stroke(14.3f, 15.0f, 11.6f, 16.1f, 1.6f);
}

void DrawDropper(const IconPen& pen)
{
    pen.Disc(14.4f, 5.4f, 2.6f);
    pen.Stroke(12.6f, 7.2f, 7.9f, 11.9f, 2.2f);
    pen.Stroke(7.9f, 11.9f, 6.6f, 13.2f, 1.6f);
    pen.Stroke(6.6f, 13.2f, 5.3f, 14.5f, 1.0f);
    pen.Disc(5.0f, 14.8f, 0.55f);
    // 护圈与管身垂直，压在橡皮头上。
    pen.Stroke(11.4f, 6.8f, 13.0f, 8.4f, 1.7f);
}

void DrawHandleFrame(const IconPen& pen, const gfx::Color& color)
{
    pen.Outline(4.2f, 4.2f, 15.8f, 15.8f, 1.4f);
    constexpr float kHandle = 1.4f;
    const float corners[4][2] = { { 4.2f, 4.2f }, { 15.8f, 4.2f }, { 4.2f, 15.8f },
                                  { 15.8f, 15.8f } };
    for (const auto& corner : corners)
    {
        pen.Fill(corner[0] - kHandle, corner[1] - kHandle, corner[0] + kHandle,
                 corner[1] + kHandle, 0.5f, color);
    }
}

void DrawRamp(const IconPen& pen)
{
    pen.Outline(3.6f, 3.6f, 16.4f, 16.4f, 1.6f);
    // 方框内由左向右排开逐渐变淡的竖条，拼出一条连续的明暗渐变。
    constexpr int kBarCount = 12;
    constexpr float kLeft = 5.0f;
    constexpr float kRight = 15.0f;
    const float barWidth = (kRight - kLeft) / static_cast<float>(kBarCount);
    for (int index = 0; index < kBarCount; ++index)
    {
        const float alpha = 0.95f - 0.075f * static_cast<float>(index);
        const float left = kLeft + barWidth * static_cast<float>(index);
        gfx::Color color = pen.Color();
        color.a *= alpha;
        pen.Fill(left, 5.2f, left + barWidth + 0.06f, 14.8f, 0.0f, color);
    }
}

void DrawLetterT(const IconPen& pen)
{
    // 字母 T：顶横杠、中竖与底部短衬线，缩小后也不会被认成加号。
    pen.Stroke(4.2f, 5.2f, 15.8f, 5.2f, 2.2f);
    pen.Stroke(10.0f, 5.2f, 10.0f, 15.4f, 2.2f);
    pen.Stroke(7.2f, 15.4f, 12.8f, 15.4f, 2.2f);
}

void DrawWand(const IconPen& pen)
{
    // 斜握的细杆收窄到笔尖，旁边两颗十字星示意"点一下选出同类颜色"。
    pen.Stroke(16.2f, 3.8f, 7.6f, 12.4f, 1.9f);
    pen.Stroke(7.6f, 12.4f, 5.8f, 14.2f, 1.0f);
    pen.Disc(5.4f, 14.6f, 0.6f);
    pen.Stroke(4.4f, 4.2f, 7.2f, 4.2f, 1.2f);
    pen.Stroke(5.8f, 2.8f, 5.8f, 5.6f, 1.2f);
    pen.Stroke(10.4f, 2.9f, 12.4f, 2.9f, 1.0f);
    pen.Stroke(11.4f, 1.9f, 11.4f, 3.9f, 1.0f);
}

void DrawPourBlock(const IconPen& pen)
{
    // 倾斜的桶身，桶口横线落在下侧，右下角一滴颜料。
    constexpr float kAngle = 0.6109f; // +35°
    pen.SlantedOutline(8.8f, 7.2f, 5.4f, 4.0f, kAngle, 1.2f);
    const float dx = std::cos(kAngle);
    const float dy = std::sin(kAngle);
    const float centerX = 8.8f + 2.8f * dx;
    const float centerY = 7.2f + 2.8f * dy;
    pen.Stroke(centerX + 4.0f * dy, centerY - 4.0f * dx, centerX - 4.0f * dy,
               centerY + 4.0f * dx, 1.4f);
    pen.Stroke(14.6f, 11.6f, 14.6f, 13.4f, 1.1f);
    pen.Disc(14.6f, 14.5f, 1.5f);
}

void DrawSegment(const IconPen& pen)
{
    // 一条斜向线段，两端各点一下表示起止点。
    pen.Stroke(4.6f, 15.4f, 15.4f, 4.6f, 1.8f);
    pen.Disc(4.4f, 15.6f, 1.3f);
    pen.Disc(15.6f, 4.4f, 1.3f);
}

void DrawFrame(const IconPen& pen)
{
    pen.Outline(4.0f, 5.2f, 16.0f, 14.8f, 0.8f);
}

void DrawOval(const IconPen& pen)
{
    pen.EllipseRing(10.0f, 10.0f, 5.8f, 4.2f, 36);
}

void DrawBezier(const IconPen& pen)
{
    // 一条 S 形曲线，两端各点一下表示可以继续追加锚点。
    constexpr float kSegments = 12.0f;
    float prevX = 3.6f;
    float prevY = 15.2f;
    for (int index = 1; index <= static_cast<int>(kSegments); ++index)
    {
        const float t = static_cast<float>(index) / kSegments;
        const float u = 1.0f - t;
        // 三次贝塞尔：(3.6,15.2) 控制点 (5.5,3.5)(14.5,16.5) 终点 (16.4,4.8)。
        const float x = u * u * u * 3.6f + 3.0f * u * u * t * 5.5f +
                        3.0f * u * t * t * 14.5f + t * t * t * 16.4f;
        const float y = u * u * u * 15.2f + 3.0f * u * u * t * 3.5f +
                        3.0f * u * t * t * 16.5f + t * t * t * 4.8f;
        pen.Stroke(prevX, prevY, x, y, 1.6f);
        prevX = x;
        prevY = y;
    }
    pen.Disc(3.6f, 15.2f, 1.2f);
    pen.Disc(16.4f, 4.8f, 1.2f);
}

void DrawVertexChain(const IconPen& pen)
{
    // 直线段首尾相接，每个拐点一个小圆点提示可以继续点击加顶点。
    constexpr float kNodes[4][2] = {
        { 3.8f, 14.8f }, { 8.4f, 5.6f }, { 13.0f, 13.2f }, { 16.8f, 4.8f }
    };
    for (int index = 1; index < 4; ++index)
    {
        pen.Stroke(kNodes[index - 1][0], kNodes[index - 1][1], kNodes[index][0],
                   kNodes[index][1], 1.6f);
    }
    for (const auto& node : kNodes)
    {
        pen.Disc(node[0], node[1], 1.2f);
    }
}

void DrawHardSquare(const IconPen& pen)
{
    // 3×3 像素格：对角与中心三格实心、其余留淡，表示"边缘只有满与零两档"的像素笔。
    // 方格比圆更像"硬边"，与画笔的笔杆、喷枪的罐身一眼就能分开。
    constexpr float kCell = 4.4f;
    constexpr float kStep = 5.4f;
    for (int gy = 0; gy < 3; ++gy)
    {
        for (int gx = 0; gx < 3; ++gx)
        {
            const bool solid = (gx == gy) || (gx == 1 && gy == 1);
            gfx::Color color = pen.Color();
            if (!solid)
            {
                color.a *= 0.28f;
            }
            const float left = 2.0f + static_cast<float>(gx) * kStep;
            const float top = 2.0f + static_cast<float>(gy) * kStep;
            pen.Fill(left, top, left + kCell, top + kCell, 0.35f, color);
        }
    }
}

void DrawSpray(const IconPen& pen)
{
    // 喷罐：竖向罐身接右上方的喷嘴，右下角散开一串大小不一的点，
    // 与画笔的"笔"形、吸管的管形区分开。
    pen.Outline(3.8f, 6.6f, 8.0f, 15.8f, 1.2f);
    pen.Stroke(8.0f, 8.2f, 10.4f, 7.4f, 1.4f);
    pen.Disc(10.9f, 7.2f, 0.7f);
    constexpr float kDots[][3] = {
        { 12.6f, 5.6f, 0.55f }, { 15.0f, 7.2f, 0.75f }, { 17.2f, 9.2f, 0.55f },
        { 12.2f, 9.6f, 0.70f }, { 14.6f, 11.4f, 0.60f }, { 16.8f, 13.6f, 0.70f },
        { 12.8f, 13.2f, 0.55f }, { 14.8f, 15.6f, 0.60f }, { 17.2f, 16.2f, 0.45f },
    };
    for (const auto& dot : kDots)
    {
        pen.Disc(dot[0], dot[1], dot[2]);
    }
}

void DrawNodePath(const IconPen& pen)
{
    // 一段折线路径，两端与拐点各放一个方块控制点，表示"选中后可以拖点改形"。
    pen.Dashed(3.8f, 15.4f, 9.2f, 5.2f, 2.2f, 1.4f);
    pen.Dashed(9.2f, 5.2f, 16.2f, 12.2f, 2.2f, 1.4f);
    constexpr float kHalf = 1.5f;
    const float nodes[3][2] = { { 3.8f, 15.4f }, { 9.2f, 5.2f }, { 16.2f, 12.2f } };
    for (const auto& node : nodes)
    {
        pen.Fill(node[0] - kHalf, node[1] - kHalf, node[0] + kHalf, node[1] + kHalf, 0.4f,
                 pen.Color());
    }
}

} // namespace

void DrawGlyph(gfx::UiRenderer& renderer, const gfx::Rect& bounds, Glyph glyph, float scale,
               const gfx::Color& color)
{
    if (bounds.IsEmpty())
    {
        return;
    }

    const IconPen pen(renderer, bounds, scale, color);
    switch (glyph)
    {
    case Glyph::Pen:
        DrawPen(pen);
        break;
    case Glyph::ChiselBlock:
        DrawChiselBlock(pen);
        break;
    case Glyph::DashedFrame:
        DrawDashedFrame(pen);
        break;
    case Glyph::Loop:
        DrawLoop(pen);
        break;
    case Glyph::Dropper:
        DrawDropper(pen);
        break;
    case Glyph::HandleFrame:
        DrawHandleFrame(pen, color);
        break;
    case Glyph::Ramp:
        DrawRamp(pen);
        break;
    case Glyph::LetterT:
        DrawLetterT(pen);
        break;
    case Glyph::Wand:
        DrawWand(pen);
        break;
    case Glyph::PourBlock:
        DrawPourBlock(pen);
        break;
    case Glyph::Segment:
        DrawSegment(pen);
        break;
    case Glyph::Frame:
        DrawFrame(pen);
        break;
    case Glyph::Oval:
        DrawOval(pen);
        break;
    case Glyph::Bezier:
        DrawBezier(pen);
        break;
    case Glyph::NodePath:
        DrawNodePath(pen);
        break;
    case Glyph::VertexChain:
        DrawVertexChain(pen);
        break;
    case Glyph::Spray:
        DrawSpray(pen);
        break;
    case Glyph::HardSquare:
        DrawHardSquare(pen);
        break;
    }
}

} // namespace ui
