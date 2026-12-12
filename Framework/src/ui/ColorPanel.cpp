#include "ui/ColorPanel.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/LayoutMetrics.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>

namespace ui
{

CircleHitWidget& CircleHitWidget::SetRadii(float outer, float inner) noexcept
{
    m_outer = outer;
    m_inner = inner;
    return *this;
}

bool CircleHitWidget::Contains(float x, float y) const noexcept
{
    if (m_outer <= 0.0f)
    {
        return false;
    }
    const float centerX = (m_bounds.left + m_bounds.right) * 0.5f;
    const float centerY = (m_bounds.top + m_bounds.bottom) * 0.5f;
    const float dx = x - centerX;
    const float dy = y - centerY;
    const float distance = std::sqrt(dx * dx + dy * dy);
    return distance <= m_outer && distance > m_inner;
}

void PressableWidget::SetCallbacks(Press press, Drag drag, Release release)
{
    m_press = std::move(press);
    m_drag = std::move(drag);
    m_release = std::move(release);
}

bool PressableWidget::OnPointerDown(const PointerInput& in)
{
    if (!Enabled())
    {
        return false;
    }
    // 按下即独占：之后这一块只认自己的移动与抬起，另一块收不到。
    m_dragging = true;
    if (m_press != nullptr && m_press(in.x, in.y))
    {
        return true;
    }
    m_dragging = false;
    return false;
}

bool PressableWidget::OnPointerMove(const PointerInput& in)
{
    if (!m_dragging)
    {
        return false;
    }
    if (m_drag != nullptr)
    {
        m_drag(in.x, in.y);
    }
    // 独占期间一律返回 true：中途划出这一块也继续由它收尾。
    return true;
}

void PressableWidget::OnPointerUp(const PointerInput& in)
{
    if (!m_dragging)
    {
        return;
    }
    // 松手位置同样结算一次，与拖动中的语义保持一致。
    if (m_drag != nullptr)
    {
        m_drag(in.x, in.y);
    }
    m_dragging = false;
    if (m_release != nullptr)
    {
        m_release();
    }
}

void PressableWidget::OnPointerCancel()
{
    m_dragging = false;
    if (m_release != nullptr)
    {
        m_release();
    }
}

namespace
{

// 面板自己的排布尺寸。控件层不认识这些行，绘制与命中都用同一份计算。
// 视图开关与列表页一致：24px 图标按钮排在标题栏右侧。
constexpr float kTitleButton = 24.0f;
constexpr float kTitleButtonGap = 6.0f;
// 滑轨行：标签与数值占上半，渐变条在下半。
constexpr float kBarRow = 40.0f;
constexpr float kBarGap = 4.0f;
constexpr float kBarTop = 20.0f;
constexpr float kBarHeight = 14.0f;
// 色板网格。
constexpr float kPaletteCell = 24.0f;
constexpr float kPaletteGap = 6.0f;
constexpr float kPalettePad = 4.0f;
constexpr int kPaletteColumns = 6;
// 色轮：整块边长有上限，面板再宽也不把环撑成怪物；环宽按半径比例取。
constexpr float kWheelMax = 168.0f;
constexpr float kWheelPad = 6.0f;
constexpr float kWheelMinSide = 72.0f;
constexpr int kRingSegments = 240;

gfx::Color HsvToRgb(float hue, float saturation, float value, float alpha)
{
    const float h = (hue - std::floor(hue)) * 6.0f;
    const float c = value * saturation;
    const float x = c * (1.0f - std::abs(std::fmod(h, 2.0f) - 1.0f));
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    switch (static_cast<int>(h) % 6)
    {
    case 0:
        r = c;
        g = x;
        break;
    case 1:
        r = x;
        g = c;
        break;
    case 2:
        g = c;
        b = x;
        break;
    case 3:
        g = x;
        b = c;
        break;
    case 4:
        r = x;
        b = c;
        break;
    default:
        r = c;
        b = x;
        break;
    }
    const float m = value - c;
    return { std::clamp(r + m, 0.0f, 1.0f), std::clamp(g + m, 0.0f, 1.0f),
             std::clamp(b + m, 0.0f, 1.0f), std::clamp(alpha, 0.0f, 1.0f) };
}

gfx::Rect ShiftUp(const gfx::Rect& rect, float offset)
{
    return { rect.left, rect.top - offset, rect.right, rect.bottom - offset };
}

// 滑轨的底：色相是 RGB 的六段折线，段内线性，所以按六段各铺一条四角渐变，
// 段内与 HsvToRgb 逐像素一致；饱和度和明度在色相固定时逐通道线性于该分量；
// 不透明度只是 alpha 线性变化。渐变统一裁进滑轨的圆角轮廓，描边只负责边界线，
// 不再让矩形渐变的直角从圆角两端露出去。
void DrawBarTrack(gfx::UiRenderer& renderer, const gfx::Rect& track, int kind, const gfx::Color& base,
                  float scale, const Theme& theme)
{
    if (track.IsEmpty())
    {
        return;
    }
    if (kind == 3)
    {
        DrawCheckerboard(renderer, track, 5.0f * scale);
    }
    float hue = 0.0f;
    float saturation = 0.0f;
    float value = 0.0f;
    ColorToHsv(base, &hue, &saturation, &value);
    if (hue < 0.0f)
    {
        hue = 0.0f;
    }

    const float radius = 4.0f * scale;
    if (kind == 0)
    {
        // 六段：段界上的颜色取同一个值，相邻两段自然接得上；右端伸半像素盖住
        // 光栅化的接缝。每段共用整条滑轨作为圆角裁剪轮廓，末段多出的半像素
        // 会被轮廓裁掉，不会再越过边框。
        for (int segment = 0; segment < 6; ++segment)
        {
            const float t0 = static_cast<float>(segment) / 6.0f;
            const float t1 = static_cast<float>(segment + 1) / 6.0f;
            const float left = track.left + track.Width() * t0;
            const float right = track.left + track.Width() * t1;
            const gfx::Color from = HsvToRgb(t0, 1.0f, 1.0f, 1.0f);
            const gfx::Color to = HsvToRgb(t1, 1.0f, 1.0f, 1.0f);
            renderer.FillGradientRoundRect({ left, track.top, right + 0.5f, track.bottom }, track,
                                           radius, from, to, from, to);
        }
    }
    else
    {
        gfx::Color from{};
        gfx::Color to{};
        switch (kind)
        {
        case 1:
            from = HsvToRgb(hue, 0.0f, value, 1.0f);
            to = HsvToRgb(hue, 1.0f, value, 1.0f);
            break;
        case 2:
            from = HsvToRgb(hue, saturation, 0.0f, 1.0f);
            to = HsvToRgb(hue, saturation, 1.0f, 1.0f);
            break;
        default:
            from = HsvToRgb(hue, saturation, value, 0.0f);
            to = HsvToRgb(hue, saturation, value, 1.0f);
            break;
        }
        renderer.FillGradientRoundRect(track, radius, from, to, from, to);
    }
    renderer.StrokeRoundedRect(track, radius, std::max(1.0f, scale), theme.border);
}

void DrawBarThumb(gfx::UiRenderer& renderer, const gfx::Rect& track, float position, float scale)
{
    const float x = track.left + std::clamp(position, 0.0f, 1.0f) * track.Width();
    const float halfWidth = 3.0f * scale;
    const float halfHeight = track.Height() * 0.5f + 3.0f * scale;
    const float centerY = (track.top + track.bottom) * 0.5f;
    const gfx::Rect thumb{ x - halfWidth, centerY - halfHeight, x + halfWidth,
                           centerY + halfHeight };
    renderer.FillRoundedRect(thumb, 2.0f * scale, { 1.0f, 1.0f, 1.0f, 0.95f });
    renderer.StrokeRoundedRect(thumb, 2.0f * scale, std::max(1.0f, scale),
                               { 0.0f, 0.0f, 0.0f, 0.45f });
}

void DrawViewButton(gfx::UiRenderer& renderer, const gfx::Rect& bounds, int kind, bool active,
                    bool hovered, bool pressed, bool focused, float scale, const Theme& theme)
{
    if (bounds.IsEmpty())
    {
        return;
    }
    const float radius = 4.0f * scale;
    gfx::Color fill = theme.panelRaised;
    if (active)
    {
        fill = theme.controlHover;
    }
    if (pressed)
    {
        fill = theme.controlPressed;
    }
    else if (hovered && !active)
    {
        fill = theme.controlHover;
    }
    renderer.FillRoundedRect(bounds, radius, fill);
    gfx::Color border = active ? theme.accent : theme.border;
    if (focused && theme.showFocusRing)
    {
        border = theme.focusRing;
    }
    renderer.StrokeRoundedRect(bounds, radius, active ? std::max(1.5f * scale, 1.0f)
                                                      : std::max(1.0f, scale),
                               border);

    const gfx::Color glyph = active ? theme.textPrimary : theme.textSecondary;
    const float cx = (bounds.left + bounds.right) * 0.5f;
    const float cy = (bounds.top + bounds.bottom) * 0.5f;
    const float hair = std::max(1.0f, scale);
    if (kind == 0)
    {
        // 三条滑轨：一眼看出"滑块视图"。
        for (int row = 0; row < 3; ++row)
        {
            const float y = cy - 5.0f * scale + static_cast<float>(row) * 5.0f * scale;
            renderer.FillRect({ cx - 7.0f * scale, y - hair * 0.5f, cx + 7.0f * scale,
                                y + hair * 0.5f },
                              glyph);
            const float knob = cx - 7.0f * scale + (3.0f + static_cast<float>(row) * 5.0f) * scale;
            renderer.FillRoundedRect({ knob - 1.5f * scale, y - 2.5f * scale,
                                       knob + 1.5f * scale, y + 2.5f * scale },
                                     1.0f * scale, glyph);
        }
    }
    else if (kind == 1)
    {
        // 3×3 方格：色板。
        const float cell = 3.5f * scale;
        const float gap = 1.5f * scale;
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
            {
                const float left = cx - (cell * 3.0f + gap * 2.0f) * 0.5f +
                                   static_cast<float>(column) * (cell + gap);
                const float top = cy - (cell * 3.0f + gap * 2.0f) * 0.5f +
                                  static_cast<float>(row) * (cell + gap);
                renderer.FillRect({ left, top, left + cell, top + cell }, glyph);
            }
        }
    }
    else
    {
        // 空心圆加一块内方块：色轮。
        const float ringRadius = 7.5f * scale;
        const int arcs = 24;
        for (int index = 0; index < arcs; ++index)
        {
            const float angle = static_cast<float>(index) / arcs * 6.2831853f;
            const float arcLength = 6.2831853f * ringRadius / arcs * 1.5f;
            renderer.FillRotatedRoundRect(
                { cx + std::cos(angle) * ringRadius - arcLength * 0.5f,
                  cy + std::sin(angle) * ringRadius - hair * 0.5f,
                  cx + std::cos(angle) * ringRadius + arcLength * 0.5f,
                  cy + std::sin(angle) * ringRadius + hair * 0.5f },
                angle + 1.5707963f, 0.0f, glyph);
        }
        const float half = 3.0f * scale;
        renderer.FillRect({ cx - half, cy - half, cx + half, cy + half }, glyph);
    }
}

// 环上的点：色相 0 在正右，逆时针加。屏幕 y 朝下，所以角度取负。
void RingPoint(const gfx::Rect& wheelRect, float radius, float hue, float* x, float* y)
{
    const float centerX = (wheelRect.left + wheelRect.right) * 0.5f;
    const float centerY = (wheelRect.top + wheelRect.bottom) * 0.5f;
    const float angle = -hue * 6.2831853f;
    *x = centerX + std::cos(angle) * radius;
    *y = centerY + std::sin(angle) * radius;
}

void DrawWheelRing(gfx::UiRenderer& renderer, const gfx::Rect& wheelRect, float radius,
                   float thickness)
{
    for (int index = 0; index < kRingSegments; ++index)
    {
        const float hue = static_cast<float>(index) / kRingSegments;
        float x = 0.0f;
        float y = 0.0f;
        RingPoint(wheelRect, radius, hue, &x, &y);
        // 段长按中心线的弧长算，乘 1.6 让相邻段互相压住，接缝处才不露底色。
        const float chord = 6.2831853f * radius / kRingSegments * 1.6f;
        const float angle = -hue * 6.2831853f + 1.5707963f;
        renderer.FillRotatedRoundRect(
            { x - chord * 0.5f, y - thickness * 0.5f, x + chord * 0.5f,
              y + thickness * 0.5f },
            angle, 0.0f, HsvToRgb(hue, 1.0f, 1.0f, 1.0f));
    }
}

// 内嵌方框：色相固定时 HSV = v × (白→纯色)，两个方向各一条一维渐变。
// 拆成两次铺而不是四个角一起给色：四角給色在三角形内部是**仿射**插值，
// 而 v×(白→纯色) 带 s·v 交叉项（双线性），对角线上会对不齐、露出接缝。
// 先横向铺白→纯色，再压一层 alpha 从 0 到 1 的黑，两次都是仿射，拼出来
// 才与 HsvToRgb 逐像素一致，也顺带消掉了原来按条带铺出来的台阶。
// 两条命令相邻同裁剪，渲染器会合成一次绘制。
void DrawWheelSquare(gfx::UiRenderer& renderer, const gfx::Rect& square, float hue, float scale,
                     const Theme& theme)
{
    if (square.IsEmpty())
    {
        return;
    }
    const gfx::Color white{ 1.0f, 1.0f, 1.0f, 1.0f };
    const gfx::Color pure = HsvToRgb(hue, 1.0f, 1.0f, 1.0f);
    renderer.FillGradientQuad(square, white, pure, white, pure);
    renderer.FillGradientQuad(square, { 0.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f },
                              { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f, 1.0f });
    renderer.StrokeRoundedRect(square, 2.0f * scale, std::max(1.0f, scale), theme.border);
}

void DrawWheelThumb(gfx::UiRenderer& renderer, float x, float y, float scale)
{
    const float radius = 5.0f * scale;
    const gfx::Rect thumb{ x - radius, y - radius, x + radius, y + radius };
    renderer.FillRoundedRect(thumb, radius, { 1.0f, 1.0f, 1.0f, 0.9f });
    renderer.StrokeRoundedRect(thumb, radius, std::max(1.0f, scale), { 0.0f, 0.0f, 0.0f, 0.55f });
}

float BarPosition(int kind, const ColorHsvState& hsv, float alpha)
{
    switch (kind)
    {
    case 0:
        return hsv.hue;
    case 1:
        return hsv.saturation;
    case 2:
        return hsv.value;
    default:
        return std::clamp(alpha, 0.0f, 1.0f);
    }
}

std::wstring BarValueText(int kind, float position)
{
    switch (kind)
    {
    case 0:
        return std::format(L"{:.0f}°", static_cast<double>(position) * 360.0);
    default:
        return std::format(L"{:.0f}%", static_cast<double>(position) * 100.0);
    }
}

std::wstring_view BarLabel(int kind)
{
    switch (kind)
    {
    case 0:
        return L"H";
    case 1:
        return L"S";
    case 2:
        return L"V";
    default:
        return L"A";
    }
}

} // namespace

gfx::Color HsvColor(float hue, float saturation, float value, float alpha)
{
    return HsvToRgb(hue, saturation, value, alpha);
}

float ColorWheelHue(const ColorPanelLayout& layout, float x, float y)
{
    if (layout.wheelRect.IsEmpty())
    {
        return 0.0f;
    }
    const float centerX = (layout.wheelRect.left + layout.wheelRect.right) * 0.5f;
    const float centerY = (layout.wheelRect.top + layout.wheelRect.bottom) * 0.5f;
    // 屏幕 y 朝下，取反后 atan2 的正方向就是逆时针，与画环时一致。
    const float angle = std::atan2(centerY - y, x - centerX) / 6.2831853f;
    const float hue = angle < 0.0f ? angle + 1.0f : angle;
    return hue >= 1.0f ? 0.0f : hue;
}

ColorPanelLayout MeasureColorPanel(const gfx::Rect& panel, float scale, const Theme& theme,
                                   const ColorViews& views)
{
    ColorPanelLayout out;
    if (panel.IsEmpty() || scale <= 0.0f)
    {
        return out;
    }

    const float padding = layout::kSidePadding * scale;
    const float barWidth = theme.scrollbarWidth * scale;
    const float barGap = theme.scrollbarGap * scale;
    out.header = TitleRect(panel, scale);
    const float contentLeft = panel.left + padding;
    const float contentRight = panel.right - padding;
    const float contentBottom = panel.bottom - padding;

    // 视图开关与列表页一致：右对齐排在标题栏里，与面板标题同处一行。
    const float button = kTitleButton * scale;
    const float buttonGap = kTitleButtonGap * scale;
    const float buttonTop = out.header.top + (out.header.Height() - button) * 0.5f;
    for (size_t index = 0; index < out.viewButtons.size(); ++index)
    {
        const float steps = static_cast<float>(out.viewButtons.size() - 1 - index);
        const float left = contentRight - button * (steps + 1.0f) - buttonGap * steps;
        out.viewButtons[index] = { left, buttonTop, left + button, buttonTop + button };
    }

    out.viewport = { contentLeft, out.header.bottom + 4.0f * scale,
                     contentRight - barWidth - barGap, contentBottom };
    if (out.viewport.Width() <= 0.0f || out.viewport.Height() <= 0.0f)
    {
        out.viewport = {};
        out.track = {};
        return out;
    }
    out.track = { contentRight - barWidth, out.viewport.top, contentRight,
                  out.viewport.bottom };

    float top = out.viewport.top;
    if (views.wheel)
    {
        const float available = out.viewport.Width();
        const float side = std::min(kWheelMax * scale, available);
        if (side >= kWheelMinSide * scale)
        {
            const float left = out.viewport.left + (available - side) * 0.5f;
            const float blockTop = top + kWheelPad * scale;
            out.wheel = { out.viewport.left, top, out.viewport.right,
                          blockTop + side + kWheelPad * scale };
            out.wheelRect = { left, blockTop, left + side, blockTop + side };
            // wheelRadius 是环的**中心线**半径：外缘因此正好落在 wheelRect 内，
            // 画环、算指示点与判定色相都用这一个半径。
            const float outer = side * 0.5f - std::max(1.0f, scale);
            out.wheelThickness = std::clamp(outer * 0.15f, 7.0f * scale, 15.0f * scale);
            out.wheelRadius = std::max(outer - out.wheelThickness * 0.5f, 1.0f);

            // 方框内接于环孔：半个边长是孔半径的 cos45°，再让出一点缝，
            // 免得方框的角正好压在环的内缘上。
            const float centerX = (out.wheelRect.left + out.wheelRect.right) * 0.5f;
            const float centerY = (out.wheelRect.top + out.wheelRect.bottom) * 0.5f;
            // 环的内缘半径：既是环带的起点，也是"环孔"的外边界——孔内整块
            // 都归方框，命中里不留死区。
            out.wheelInner = std::max(out.wheelRadius - out.wheelThickness * 0.5f, 0.0f);
            // 方框的角落在环内缘之内，并且让出一个指示点的余量：指示点画在方框
            // 边界上，半径 5px，不留余量时点它的外侧会落进环带，变成"拖方框却
            // 转了色相"。
            const float half =
                std::max(out.wheelInner - 7.0f * scale, 0.0f) * 0.7071f;
            if (half > 6.0f * scale)
            {
                out.wheelSquare = { centerX - half, centerY - half, centerX + half,
                                    centerY + half };
            }
            else
            {
                out.wheelSquare = {};
            }
            top = out.wheel.bottom + 2.0f * scale;
        }
    }

    if (views.hsv)
    {
        for (int index = 0; index < kColorBarCount; ++index)
        {
            const float rowTop = top + static_cast<float>(index) * (kBarRow + kBarGap) * scale;
            out.barRows[static_cast<size_t>(index)] = { out.viewport.left, rowTop,
                                                        out.viewport.right,
                                                        rowTop + kBarRow * scale };
            out.barTracks[static_cast<size_t>(index)] = {
                out.viewport.left, rowTop + kBarTop * scale, out.viewport.right,
                rowTop + (kBarTop + kBarHeight) * scale
            };
        }
        top += static_cast<float>(kColorBarCount) * (kBarRow + kBarGap) * scale + 4.0f * scale;
    }

    if (views.palette)
    {
        const int total = std::max(0, views.paletteCount) + 1;
        const float cellPitch = (kPaletteCell + kPaletteGap) * scale;
        for (int index = 0; index < total; ++index)
        {
            const float left = out.viewport.left +
                               static_cast<float>(index % kPaletteColumns) * cellPitch;
            const float cellTop =
                top + kPalettePad * scale +
                static_cast<float>(index / kPaletteColumns) * cellPitch;
            const gfx::Rect cell{ left, cellTop, left + kPaletteCell * scale,
                                  cellTop + kPaletteCell * scale };
            if (index + 1 == total)
            {
                out.paletteAdd = cell;
            }
            else
            {
                out.paletteCells.push_back(cell);
            }
        }
        // 格子间距算在 pitch 里，最后一列/最后一行不需要 trailing gap；另外补一条
        // 说明行的高度，让“加入当前色”的提示不会被下方的固定区压住。
        const int rows = (total + kPaletteColumns - 1) / kPaletteColumns;
        top += static_cast<float>(rows) * cellPitch - kPaletteGap * scale +
               2.0f * kPalettePad * scale + 18.0f * scale;
    }

    out.contentHeight = std::max(0.0f, top - out.viewport.top);
    return out;
}

void ColorPanel::SetIds(const ColorPanelIds& ids) noexcept
{
    m_ids = ids;
    SetScrollWidget(IdAt(kScrollSlot));
}

WidgetId ColorPanel::PaletteAt(size_t index) const noexcept
{
    return m_ids.paletteBase == kNoWidget ? kNoWidget
                                          : m_ids.paletteBase + static_cast<WidgetId>(index);
}

// 标题栏上的开关不随视图滚动，判定命中时要与滚动内容分开处理。
bool ColorPanel::IsFixedItem(WidgetId id) const noexcept
{
    if (m_ids.base == kNoWidget || id == kNoWidget)
    {
        return false;
    }
    return id == IdAt(kViewWheelSlot) || id == IdAt(kViewHsvSlot) ||
           id == IdAt(kViewPaletteSlot);
}

ColorPanel::ColorPanel()
{
    // 两块色轮控件共用一个写法：按下开始拖、移动交给宿主换算、抬手收尾。
    // 环改色相、方框改饱和度与明度，区别只在 BeginWheelDrag 的分区参数上。
    m_wheelRing.SetCallbacks(
        [this](float x, float y) { return BeginWheelDrag(WheelPart::Ring, x, y); },
        [this](float x, float y) { ApplyWheelAt(x, y); },
        [this]() { m_wheelDrag = WheelPart::None; });
    m_wheelSquare.SetCallbacks(
        [this](float x, float y) { return BeginWheelDrag(WheelPart::Square, x, y); },
        [this](float x, float y) { ApplyWheelAt(x, y); },
        [this]() { m_wheelDrag = WheelPart::None; });
    // 四条滑轨同一套手势，区别只在"改哪个分量"，由下标回答。
    for (int index = 0; index < kColorBarCount; ++index)
    {
        m_bars[static_cast<size_t>(index)].SetCallbacks(
            [this, index](float x, float y) { return BeginBarDrag(index, x, y); },
            [this](float x, float y) { ApplyBarAt(x, y); },
            [this]() { m_barDrag = -1; });
    }
    // 视图开关与色板格子只有点击：各自把 id 转告宿主，动作由宿主决定。
    for (size_t index = 0; index < m_viewButtons.size(); ++index)
    {
        m_viewButtons[index].SetClick([this, index]()
        {
            if (m_click != nullptr)
            {
                m_click(m_clickContext, IdAt(kViewWheelSlot + static_cast<WidgetId>(index)));
            }
        });
    }
    for (size_t index = 0; index < m_paletteCells.size(); ++index)
    {
        m_paletteCells[index].SetClick([this, index]()
        {
            if (m_click != nullptr)
            {
                m_click(m_clickContext, PaletteAt(index));
            }
        });
    }
    m_paletteAddCell.SetClick([this]()
    {
        if (m_click != nullptr && m_ids.paletteAdd != kNoWidget)
        {
            m_click(m_clickContext, m_ids.paletteAdd);
        }
    });
}

void ColorPanel::SetViews(const ColorViews& views) noexcept
{
    m_views = views;
    m_views.paletteCount = std::clamp(m_views.paletteCount, 0, kPaletteCapacity);
}

void ColorPanel::SetModel(const ColorPanelModel& model) noexcept
{
    m_model = model;
}

void ColorPanel::SetEditCallback(ColorEdit callback, void* context) noexcept
{
    m_edit = callback;
    m_editContext = context;
}

void ColorPanel::SetClickCallback(Click callback, void* context) noexcept
{
    m_click = callback;
    m_clickContext = context;
}

PanelFrame ColorPanel::Measure(const gfx::Rect& panel, float scale,
                                   const Theme& theme) const
{
    m_layout = MeasureColorPanel(panel, scale, theme, m_views);
    return MakeFrame(m_layout.header, m_layout.viewport, m_layout.track, m_layout.contentHeight);
}

void ColorPanel::BuildHits(const gfx::Rect& panel, float scale, const Theme& theme,
                           std::vector<PanelHit>& out) const
{
    const ColorPanelLayout lay = MeasureColorPanel(panel, scale, theme, m_views);
    // 布局在这里重算一次并缓存：命中要用环内缘半径，而 HitContent 拿不到 scale。
    m_layout = lay;

    for (size_t index = 0; index < lay.viewButtons.size(); ++index)
    {
        // 开关是固定项：按标题栏的绝对坐标登记，不随视图滚动；
        // 点击语义由控件自己收尾，面板只负责把 id 转告宿主。
        ClickWidget& button = m_viewButtons[index];
        button.SetId(IdAt(kViewWheelSlot + static_cast<WidgetId>(index)));
        button.SetBounds(lay.viewButtons[index]);
        out.push_back({ lay.viewButtons[index], button.Id(), &button });
    }

    // 色轮先登记外环，再登记方框：命中表倒序扫描，方框因此优先认领自己的区域。
    if (!lay.wheelRect.IsEmpty())
    {
        // 外环的命中是环带：包围盒四角与环孔都不算，形状由控件自己判断。
        m_wheelRing.SetId(IdAt(kWheelRingSlot));
        m_wheelRing.SetBounds(lay.wheelRect);
        m_wheelRing.SetRadii(lay.wheelRect.Width() * 0.5f + 2.0f, lay.wheelInner);
        out.push_back({ lay.wheelRect, IdAt(kWheelRingSlot), &m_wheelRing });
    }
    if (!lay.wheelSquare.IsEmpty() && lay.wheelInner > 0.0f)
    {
        // 环孔整块归方框：命中形状是内圆盘，方框之外那一圈空白也归它，
        // 与拖动逻辑"孔内不留死区"保持一致。
        m_wheelSquare.SetId(IdAt(kWheelSquareSlot));
        m_wheelSquare.SetBounds(lay.wheelSquare);
        m_wheelSquare.SetRadii(lay.wheelInner);
        out.push_back({ lay.wheelSquare, IdAt(kWheelSquareSlot), &m_wheelSquare });
    }

    for (int index = 0; index < kColorBarCount; ++index)
    {
        const gfx::Rect& row = lay.barRows[static_cast<size_t>(index)];
        if (!row.IsEmpty())
        {
            // 整行命中，形状用默认矩形；拖动会话留在这一条的控件上。
            ColorBarHit& bar = m_bars[static_cast<size_t>(index)];
            bar.SetId(IdAt(kBarSlot + static_cast<WidgetId>(index)));
            bar.SetBounds(row);
            out.push_back({ row, bar.Id(), &bar });
        }
    }
    for (size_t index = 0; index < lay.paletteCells.size(); ++index)
    {
        // 格子只有点击：按下时由控件认领，抬手时转告宿主选了哪一格。
        ClickWidget& cell = m_paletteCells[index];
        cell.SetId(PaletteAt(index));
        cell.SetBounds(lay.paletteCells[index]);
        out.push_back({ lay.paletteCells[index], cell.Id(), &cell });
    }
    if (!lay.paletteAdd.IsEmpty())
    {
        // "加入当前色"那一格同样是点击：动作归宿主，面板只报 id。
        m_paletteAddCell.SetId(m_ids.paletteAdd);
        m_paletteAddCell.SetBounds(lay.paletteAdd);
        out.push_back({ lay.paletteAdd, m_ids.paletteAdd, &m_paletteAddCell });
    }
}

WidgetId ColorPanel::HitContent(float x, float y, const UiState& state,
                                    const PanelFrame& frame,
                                    const std::vector<PanelHit>& hits) const
{
    // 滚动条由区域认领，这里只处理内容。
    // 固定项按绝对坐标认领：它们不随视图滚动，套上偏移会既点不到也画不准。
    for (auto item = hits.rbegin(); item != hits.rend(); ++item)
    {
        if (IsFixedItem(item->id) && HitTestItem(*item, x, y, state))
        {
            return item->id;
        }
    }

    if (frame.content.IsEmpty() || !frame.content.Contains(x, y))
    {
        return kNoWidget;
    }
    const float offset = ScrollOffset(state);

    // 色轮的两块登记了控件本体：环带与环孔的边界由控件自己判断，
    // 这里不再重复写"包围盒四角不算、孔内归方框"的几何分支。
    for (auto item = hits.rbegin(); item != hits.rend(); ++item)
    {
        if (IsFixedItem(item->id))
        {
            continue;
        }
        if (HitTestItem(*item, x, y + offset, state))
        {
            return item->id;
        }
    }
    return kNoWidget;
}

void ColorPanel::Draw(const PanelPaint& paint) const
{
    const ColorPanelLayout lay = MeasureColorPanel(paint.panel, paint.scale, paint.theme, m_views);
    if (lay.header.IsEmpty())
    {
        return;
    }

    const UiState& state = paint.state;
    const float scroll = Scroll().Offset();
    const float scale = paint.scale;
    const gfx::Color color = m_model.color;
    const ColorHsvState& hsv = m_model.hsv;
    const float hue = hsv.hue;

    // 视图开关在标题栏里，与面板标题同一行，不参与滚动。
    paint.renderer.PushClip(lay.header);
    DrawViewButton(paint.renderer, lay.viewButtons[0], 2, m_views.wheel,
                   state.IsHovered(IdAt(kViewWheelSlot)),
                   state.IsPressed(IdAt(kViewWheelSlot)),
                   state.IsFocused(IdAt(kViewWheelSlot)), scale, paint.theme);
    DrawViewButton(paint.renderer, lay.viewButtons[1], 0, m_views.hsv,
                   state.IsHovered(IdAt(kViewHsvSlot)),
                   state.IsPressed(IdAt(kViewHsvSlot)),
                   state.IsFocused(IdAt(kViewHsvSlot)), scale, paint.theme);
    DrawViewButton(paint.renderer, lay.viewButtons[2], 1, m_views.palette,
                   state.IsHovered(IdAt(kViewPaletteSlot)),
                   state.IsPressed(IdAt(kViewPaletteSlot)),
                   state.IsFocused(IdAt(kViewPaletteSlot)), scale, paint.theme);
    paint.renderer.PopClip();

    if (!lay.viewport.IsEmpty())
    {
        paint.renderer.PushClip(lay.viewport);
        if (m_views.wheel && !lay.wheelRect.IsEmpty())
        {
            const gfx::Rect wheelRect = ShiftUp(lay.wheelRect, scroll);
            const gfx::Rect square = ShiftUp(lay.wheelSquare, scroll);
            DrawWheelRing(paint.renderer, wheelRect, lay.wheelRadius, lay.wheelThickness);
            DrawWheelSquare(paint.renderer, square, hue, scale, paint.theme);

            float markerX = 0.0f;
            float markerY = 0.0f;
            RingPoint(wheelRect, lay.wheelRadius, hue, &markerX, &markerY);
            DrawWheelThumb(paint.renderer, markerX, markerY, scale);
            if (!square.IsEmpty())
            {
                DrawWheelThumb(paint.renderer,
                               square.left + hsv.saturation * square.Width(),
                               square.bottom - hsv.value * square.Height(), scale);
            }
        }
        if (m_views.hsv)
        {
            for (int index = 0; index < kColorBarCount; ++index)
            {
                const size_t slot = static_cast<size_t>(index);
                const gfx::Rect row = ShiftUp(lay.barRows[slot], scroll);
                const gfx::Rect track = ShiftUp(lay.barTracks[slot], scroll);
                const WidgetId id = IdAt(kBarSlot + static_cast<WidgetId>(index));
                const gfx::Rect labelRow{ row.left, row.top, row.right,
                                          row.top + kBarTop * scale };
                gfx::TextStyle style = paint.theme.bodyStyle;
                style.color = state.IsHovered(id) ? paint.theme.textPrimary
                                                  : paint.theme.textSecondary;
                paint.text.DrawTextLeft(paint.renderer, labelRow, 0.0f, BarLabel(index),
                                        style);
                const float position = BarPosition(index, hsv, color.a);
                paint.text.DrawTextRight(paint.renderer, labelRow, 0.0f,
                                         BarValueText(index, position),
                                         paint.theme.captionStyle);
                DrawBarTrack(paint.renderer, track, index, color, scale, paint.theme);
                DrawBarThumb(paint.renderer, track, position, scale);
            }
        }

        if (m_views.palette)
        {
            for (size_t index = 0; index < lay.paletteCells.size(); ++index)
            {
                const WidgetId id = PaletteAt(index);
                const gfx::Color swatch =
                    index < m_model.swatches.size() ? m_model.swatches[index] : gfx::Color{};
                DrawColorChip(paint.renderer, ShiftUp(lay.paletteCells[index], scroll),
                                  swatch, state.IsHovered(id), false, state.IsFocused(id),
                                  scale, paint.theme);
            }

            if (!lay.paletteAdd.IsEmpty())
            {
                const gfx::Rect add = ShiftUp(lay.paletteAdd, scroll);
                const float radius = 4.0f * scale;
                const bool hovered = state.IsHovered(m_ids.paletteAdd);
                const bool pressed = state.IsPressed(m_ids.paletteAdd);
                gfx::Color fill = paint.theme.panelRaised;
                if (pressed)
                {
                    fill = paint.theme.controlPressed;
                }
                else if (hovered)
                {
                    fill = paint.theme.controlHover;
                }
                paint.renderer.FillRoundedRect(add, radius, fill);
                gfx::Color border =
                    hovered ? paint.theme.textSecondary : paint.theme.border;
                if (state.IsFocused(m_ids.paletteAdd) && paint.theme.showFocusRing)
                {
                    border = paint.theme.focusRing;
                }
                paint.renderer.StrokeRoundedRect(add, radius, std::max(1.0f, scale), border);

                const gfx::Color glyph =
                    hovered || pressed ? paint.theme.textPrimary : paint.theme.textSecondary;
                const float centerX = (add.left + add.right) * 0.5f;
                const float centerY = (add.top + add.bottom) * 0.5f;
                const float half = 5.0f * scale;
                const float thickness = std::max(1.5f * scale, 1.0f);
                paint.renderer.FillRect({ centerX - half, centerY - thickness * 0.5f,
                                          centerX + half, centerY + thickness * 0.5f },
                                        glyph);
                paint.renderer.FillRect({ centerX - thickness * 0.5f, centerY - half,
                                          centerX + thickness * 0.5f, centerY + half },
                                        glyph);
            }
        }
        paint.renderer.PopClip();
    }

    DrawScrollbar(paint.renderer, state, paint.theme);
}

bool ColorPanel::IsOverWheelSquare(float x, float y) const
{
    if (!m_views.wheel || m_layout.viewport.IsEmpty() || m_layout.wheelSquare.IsEmpty())
    {
        return false;
    }
    // 与绘制同一套坐标：内容按滚动偏移上移，视口本身不动。
    return m_layout.viewport.Contains(x, y) &&
           ShiftUp(m_layout.wheelSquare, Scroll().Offset()).Contains(x, y);
}

ColorPanel::WheelPart ColorPanel::HitWheelPart(float x, float y) const
{
    const ColorPanelLayout& lay = m_layout;
    if (lay.wheelRect.IsEmpty())
    {
        return WheelPart::None;
    }
    // 只有落在色轮块附近才按环带判定。色轮下方的滑轨与色板仍归各自的命中项，
    // 否则色轮可见时它们会被这里的"空处"一并吞掉。
    if (x < lay.wheelRect.left - 2.0f || x > lay.wheelRect.right + 2.0f ||
        y < lay.wheelRect.top - 2.0f || y > lay.wheelRect.bottom + 2.0f)
    {
        return WheelPart::None;
    }
    const float centerX = (lay.wheelRect.left + lay.wheelRect.right) * 0.5f;
    const float centerY = (lay.wheelRect.top + lay.wheelRect.bottom) * 0.5f;
    const float dx = x - centerX;
    const float dy = y - centerY;
    const float distance = std::sqrt(dx * dx + dy * dy);
    // 环孔整块归方框（含方框外那一圈空白与压在方框边界上的指示点），
    // 环带归外环，包围盒四角两边都不算。孔内不留死区：按下去总有响应。
    if (!lay.wheelSquare.IsEmpty() && lay.wheelInner > 0.0f && distance <= lay.wheelInner)
    {
        return WheelPart::Square;
    }
    if (distance <= lay.wheelRect.Width() * 0.5f + 2.0f)
    {
        return WheelPart::Ring;
    }
    return WheelPart::None;
}

bool ColorPanel::BeginWheelDrag(WheelPart part, float x, float y)
{
    if (part == WheelPart::None || m_edit == nullptr)
    {
        return false;
    }
    // 按下的那一下就要生效：与拖动中的语义完全一致。
    m_wheelDrag = part;
    m_barDrag = -1;
    m_dragHsv = m_model.hsv;
    m_dragAlpha = m_model.color.a;
    ApplyWheelAt(x, y);
    return true;
}

bool ColorPanel::ApplyWheelAt(float x, float y)
{
    if (m_wheelDrag == WheelPart::None || m_edit == nullptr)
    {
        return false;
    }
    float hue = m_dragHsv.hue;
    float saturation = m_dragHsv.saturation;
    float value = m_dragHsv.value;
    if (m_wheelDrag == WheelPart::Ring)
    {
        hue = ColorWheelHue(m_layout, x, y);
    }
    else
    {
        const gfx::Rect& square = m_layout.wheelSquare;
        if (square.IsEmpty())
        {
            return false;
        }
        saturation =
            std::clamp((x - square.left) / std::max(square.Width(), 1.0f), 0.0f, 1.0f);
        value =
            std::clamp((square.bottom - y) / std::max(square.Height(), 1.0f), 0.0f, 1.0f);
    }
    if (hue == m_dragHsv.hue && saturation == m_dragHsv.saturation &&
        value == m_dragHsv.value)
    {
        return false;
    }
    m_dragHsv = { hue, saturation, value };
    m_edit(m_editContext, hue, saturation, value, m_dragAlpha);
    return true;
}

bool ColorPanel::BeginBarDrag(int index, float x, float y)
{
    if (index < 0 || index >= kColorBarCount || m_edit == nullptr)
    {
        return false;
    }
    m_barDrag = index;
    m_wheelDrag = WheelPart::None;
    m_dragHsv = m_model.hsv;
    m_dragAlpha = m_model.color.a;
    ApplyBarAt(x, y);
    return true;
}

bool ColorPanel::ApplyBarAt(float x, float y)
{
    if (m_barDrag < 0 || m_barDrag >= kColorBarCount || m_edit == nullptr)
    {
        return false;
    }
    const gfx::Rect& track = m_layout.barTracks[static_cast<size_t>(m_barDrag)];
    if (track.IsEmpty())
    {
        return false;
    }
    const float t =
        std::clamp((x - track.left) / std::max(track.Width(), 1.0f), 0.0f, 1.0f);
    ColorHsvState hsv = m_dragHsv;
    float alpha = m_dragAlpha;
    switch (m_barDrag)
    {
    case 0:
        hsv.hue = t;
        break;
    case 1:
        hsv.saturation = t;
        break;
    case 2:
        hsv.value = t;
        break;
    default:
        alpha = t;
        break;
    }
    if (hsv.hue == m_dragHsv.hue && hsv.saturation == m_dragHsv.saturation &&
        hsv.value == m_dragHsv.value && alpha == m_dragAlpha)
    {
        return false;
    }
    m_dragHsv = hsv;
    m_dragAlpha = alpha;
    m_edit(m_editContext, hsv.hue, hsv.saturation, hsv.value, alpha);
    return true;
}

bool ColorPanel::Activate(WidgetId id)
{
    for (ClickWidget& button : m_viewButtons)
    {
        if (button.Id() == id)
        {
            return button.Activate();
        }
    }
    for (ClickWidget& cell : m_paletteCells)
    {
        if (cell.Id() == id)
        {
            return cell.Activate();
        }
    }
    if (m_paletteAddCell.Id() == id)
    {
        return m_paletteAddCell.Activate();
    }
    return false;
}

bool ColorPanel::OnPointerDown(const PointerInput& in)
{
    if (m_edit == nullptr)
    {
        return false;
    }
    // 与 HitContent 同一条边界：视口外（标题条、被裁掉的下半截滑轨、滚动条）
    // 不认领，否则滚动后按在视口下方会把指针抢走。
    const float screenY = in.y - Scroll().Offset();
    if (m_layout.viewport.IsEmpty() || !m_layout.viewport.Contains(in.x, screenY))
    {
        return false;
    }
    // 先问色轮控件：它们自己判断形状，也自己判断这次按下归不归自己。
    // 方框盖在环孔里，所以要排在环前面问。
    if (m_wheelSquare.Contains(in.x, in.y) && m_wheelSquare.OnPointerDown(in))
    {
        return true;
    }
    if (m_wheelRing.Contains(in.x, in.y) && m_wheelRing.OnPointerDown(in))
    {
        return true;
    }
    // 滑轨同理：谁能命中谁自己接，按下的那一条独占这次拖动。
    for (int index = 0; index < kColorBarCount; ++index)
    {
        ColorBarHit& bar = m_bars[static_cast<size_t>(index)];
        if (bar.Bounds().Contains(in.x, in.y) && bar.OnPointerDown(in))
        {
            return true;
        }
    }
    return false;
}

bool ColorPanel::OnPointerMove(const PointerInput& in)
{
    // 按拖拽起点决定改哪一组：从环上按下去就一直调色相，中途划过方框也不切换，
    // 否则拖过圆心时颜色会突然跳到方框的饱和度上。滑轨同理。
    if (m_barDrag >= 0 && m_barDrag < kColorBarCount)
    {
        return m_bars[static_cast<size_t>(m_barDrag)].OnPointerMove(in);
    }
    if (m_wheelRing.Dragging())
    {
        return m_wheelRing.OnPointerMove(in);
    }
    return m_wheelSquare.Dragging() && m_wheelSquare.OnPointerMove(in);
}

void ColorPanel::OnPointerUp(const PointerInput& in)
{
    if (m_barDrag >= 0 && m_barDrag < kColorBarCount)
    {
        m_bars[static_cast<size_t>(m_barDrag)].OnPointerUp(in);
        return;
    }
    if (m_wheelRing.Dragging())
    {
        m_wheelRing.OnPointerUp(in);
        return;
    }
    if (m_wheelSquare.Dragging())
    {
        m_wheelSquare.OnPointerUp(in);
        return;
    }
}

void ColorPanel::OnPointerCancel()
{
    // 各控件自己作废拖动会话，面板只把语义标记清掉。
    m_wheelRing.OnPointerCancel();
    m_wheelSquare.OnPointerCancel();
    for (ColorBarHit& bar : m_bars)
    {
        bar.OnPointerCancel();
    }
    m_wheelDrag = WheelPart::None;
    m_barDrag = -1;
}

} // namespace ui
