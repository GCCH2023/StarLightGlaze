#include "ui/Control.h"
#include "ui/ControlDraw.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Key.h"
#include "ui/TextField.h"
#include "ui/Theme.h"
#include "ui/ValueScale.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace ui
{
namespace
{
    gfx::Rect Intersect(const gfx::Rect& a, const gfx::Rect& b)
    {
        return { std::max(a.left, b.left), std::max(a.top, b.top),
                 std::min(a.right, b.right), std::min(a.bottom, b.bottom) };
    }

    // 图标用归一化坐标拼矩形，随按钮尺寸缩放；不依赖字体回退。
    void DrawControlGlyph(gfx::UiRenderer& renderer, gfx::TextRenderer& text,
                          const gfx::Rect& bounds, ControlIcon icon, const gfx::Color& color,
                          float scale)
    {
        const float size = std::min(bounds.Width(), bounds.Height());
        if (icon == ControlIcon::None || size <= 0.0f)
        {
            return;
        }

        const float left = bounds.left + (bounds.Width() - size) * 0.5f;
        const float top = bounds.top + (bounds.Height() - size) * 0.5f;
        const float stroke = std::max(1.0f, 1.2f * scale);
        const auto box = [&](float x0, float y0, float x1, float y1) {
            return gfx::Rect{ left + x0 * size, top + y0 * size, left + x1 * size,
                              top + y1 * size };
        };

        switch (icon)
        {
        case ControlIcon::Folder:
            renderer.FillRoundedRect(box(0.10f, 0.20f, 0.40f, 0.36f), size * 0.03f, color);
            renderer.FillRoundedRect(box(0.10f, 0.28f, 0.90f, 0.80f), size * 0.05f, color);
            break;
        case ControlIcon::Path:
        {
            // 斜向路径 + 两端锚点，和文件夹、加减号区分开。
            const float thickness = size * 0.10f;
            renderer.FillRotatedRoundRect(
                { left + size * 0.22f, top + size * 0.5f - thickness * 0.5f,
                  left + size * 0.78f, top + size * 0.5f + thickness * 0.5f },
                -0.7853982f, thickness * 0.5f, color);
            renderer.FillRoundedRect(box(0.10f, 0.68f, 0.30f, 0.88f), size * 0.02f, color);
            renderer.FillRoundedRect(box(0.70f, 0.12f, 0.90f, 0.32f), size * 0.02f, color);
            break;
        }
        case ControlIcon::Plus:
        case ControlIcon::Minus:
            renderer.FillRect(box(0.18f, 0.46f, 0.82f, 0.54f), color);
            if (icon == ControlIcon::Plus)
            {
                renderer.FillRect(box(0.46f, 0.18f, 0.54f, 0.82f), color);
            }
            break;
        case ControlIcon::Eye:
        case ControlIcon::EyeOff:
        {
            const gfx::Rect lens = box(0.08f, 0.32f, 0.92f, 0.68f);
            gfx::Color lensColor = color;
            if (icon == ControlIcon::EyeOff)
            {
                lensColor.a *= 0.55f;
            }
            renderer.StrokeRoundedRect(lens, lens.Height() * 0.5f, stroke, lensColor);
            if (icon == ControlIcon::Eye)
            {
                const float radius = size * 0.09f;
                const float cx = (lens.left + lens.right) * 0.5f;
                const float cy = (lens.top + lens.bottom) * 0.5f;
                renderer.FillRoundedRect({ cx - radius, cy - radius, cx + radius, cy + radius },
                                         radius, color);
            }
            else
            {
                // 斜杠在低分辨率下会糊成一片，用横杠表示"关闭"。
                renderer.FillRect(box(0.06f, 0.46f, 0.94f, 0.54f), color);
            }
            break;
        }
        case ControlIcon::Lock:
        case ControlIcon::LockOpen:
        {
            const bool closed = icon == ControlIcon::Lock;
            const gfx::Rect body = box(0.22f, 0.44f, 0.78f, 0.86f);
            const float bodyRadius = size * 0.06f;
            // 锁梁：闭合时两腿都落到锁体，打开时右腿抬起来。
            renderer.FillRect(box(0.32f, 0.14f, 0.40f, 0.50f), color);
            renderer.FillRect(box(0.32f, 0.14f, 0.68f, 0.22f), color);
            renderer.FillRect(box(closed ? 0.60f : 0.64f, 0.14f, closed ? 0.68f : 0.72f,
                                  closed ? 0.50f : 0.30f),
                              color);
            if (closed)
            {
                renderer.FillRoundedRect(body, bodyRadius, color);
            }
            else
            {
                renderer.StrokeRoundedRect(body, bodyRadius, stroke, color);
            }
            break;
        }
        case ControlIcon::Undo:
            renderer.FillRect(box(0.26f, 0.30f, 0.78f, 0.38f), color);
            renderer.FillRect(box(0.26f, 0.30f, 0.34f, 0.62f), color);
            renderer.FillRect(box(0.26f, 0.54f, 0.64f, 0.62f), color);
            break;
        case ControlIcon::Redo:
            renderer.FillRect(box(0.22f, 0.30f, 0.74f, 0.38f), color);
            renderer.FillRect(box(0.66f, 0.30f, 0.74f, 0.62f), color);
            renderer.FillRect(box(0.36f, 0.54f, 0.74f, 0.62f), color);
            break;
        case ControlIcon::Check:
        {
            gfx::TextStyle style;
            style.size = size * 0.9f;
            style.weight = 700;
            style.color = color;
            text.DrawTextCentered(renderer, bounds, L"✓", style);
            break;
        }
        case ControlIcon::ClipMask:
        {
            // 上沿横线代表基底，向下的箭头代表被压进基底 alpha 的当前层。
            renderer.FillRoundedRect(box(0.14f, 0.14f, 0.86f, 0.24f), size * 0.02f, color);
            renderer.FillRect(box(0.45f, 0.32f, 0.55f, 0.62f), color);
            // 箭头用上下两条递减的横杠堆出三角，小尺寸下比斜线干净。
            renderer.FillRect(box(0.30f, 0.60f, 0.70f, 0.70f), color);
            renderer.FillRect(box(0.38f, 0.72f, 0.62f, 0.82f), color);
            break;
        }
        case ControlIcon::None:
            break;
        }
    }
}

ControlState QueryControl(const UiState& state, WidgetId id, bool enabled)
{
    ControlState out;
    out.enabled = enabled;
    out.hovered = enabled && state.IsHovered(id);
    out.pressed = enabled && state.IsPressed(id);
    out.focused = enabled && state.IsFocused(id);
    return out;
}

bool IsControlActivationKey(unsigned key) noexcept
{
    return key == key::Enter || key == key::Space;
}

bool IsSliderAdjustKey(unsigned key) noexcept
{
    return key == key::Left || key == key::Right || key == key::Up || key == key::Down ||
           key == key::Home || key == key::End;
}

float AdjustSliderValue(unsigned key, float value, bool fine) noexcept
{
    const float step = SliderStep(fine);
    switch (key)
    {
    case key::Left:
    case key::Down:
        return std::clamp(value - step, 0.0f, 1.0f);
    case key::Right:
    case key::Up:
        return std::clamp(value + step, 0.0f, 1.0f);
    case key::Home:
        return 0.0f;
    case key::End:
        return 1.0f;
    default:
        return value;
    }
}

Button::Button(WidgetId id, const gfx::Rect& bounds) noexcept : Widget(id, bounds) {}

Button& Button::SetLabel(std::wstring_view label) noexcept
{
    m_label = label;
    return *this;
}

Button& Button::SetIcon(ControlIcon icon) noexcept
{
    m_icon = icon;
    return *this;
}

Button& Button::SetToggle(bool active) noexcept
{
    m_toggle = true;
    m_active = active;
    return *this;
}

Button& Button::SetCompact(bool compact) noexcept
{
    m_compact = compact;
    return *this;
}

Button& Button::SetEnabled(bool enabled) noexcept
{
    Widget::SetEnabled(enabled);
    return *this;
}

bool Button::HitTest(float x, float y) const noexcept
{
    return m_enabled && m_bounds.Contains(x, y);
}

WidgetId Button::HitTest(float x, float y, const UiState&) const noexcept
{
    return HitTest(x, y) ? m_id : kNoWidget;
}

bool Button::HandlesKey(unsigned key) const noexcept
{
    return m_enabled && IsControlActivationKey(key);
}

bool Button::OnKey(const KeyInput& in)
{
    return HandlesKey(in.key);
}

void Button::Draw(const WidgetDrawContext& context) const
{
    Draw(context.renderer, context.text, context.state, context.theme, context.scale);
}

void Button::Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const UiState& state,
                  const Theme& theme, float scale) const
{
    if (m_bounds.IsEmpty())
    {
        return;
    }

    const ControlState st = QueryControl(state, m_id, m_enabled);
    const float radius = 4.0f * scale;
    const float hairline = std::max(1.0f, scale);

    if (!m_compact)
    {
        gfx::Color fill = theme.panelRaised;
        if (st.pressed)
        {
            fill = theme.controlPressed;
        }
        else if (st.hovered)
        {
            fill = theme.controlHover;
        }
        else if (m_toggle && m_active)
        {
            // 保持型按钮的激活态与紧凑形态同一套语义，只差常态底色。
            fill = theme.accentSoft;
        }
        renderer.FillRoundedRect(m_bounds, radius, fill);

        gfx::Color border = theme.border;
        if (st.focused && theme.showFocusRing)
        {
            border = theme.focusRing;
        }
        else if (st.hovered)
        {
            border = theme.textSecondary;
        }
        else if (m_toggle && m_active)
        {
            border = theme.accent;
        }
        renderer.StrokeRoundedRect(m_bounds, radius, hairline, border);
    }
    else if (st.pressed)
    {
        renderer.FillRoundedRect(m_bounds, radius, theme.controlPressed);
    }
    else if (st.hovered)
    {
        renderer.FillRoundedRect(m_bounds, radius, theme.controlHover);
    }
    else if (m_toggle && m_active)
    {
        renderer.FillRoundedRect(m_bounds, radius, theme.accentSoft);
    }

    if (st.focused)
    {
        DrawFocusRing(renderer, m_bounds, radius, scale, theme);
    }

    gfx::Color content = theme.textSecondary;
    if (m_toggle && m_active)
    {
        content = theme.accent;
    }
    if (st.hovered || st.pressed)
    {
        content = theme.textPrimary;
    }
    if (!m_enabled)
    {
        content.a *= 0.4f;
    }

    const float padding = (m_compact ? 4.0f : 8.0f) * scale;
    const float extent = std::min(m_bounds.Width(), m_bounds.Height());
    const float iconSize = std::max(0.0f, std::min(extent - padding, extent * 0.62f));
    const float centerY = (m_bounds.top + m_bounds.bottom) * 0.5f;

    float labelLeft = m_bounds.left + padding;
    if (m_icon != ControlIcon::None)
    {
        const float iconLeft = m_label.empty()
            ? (m_bounds.left + m_bounds.right - iconSize) * 0.5f
            : m_bounds.left + padding;
        DrawControlGlyph(renderer, text,
                         { iconLeft, centerY - iconSize * 0.5f, iconLeft + iconSize,
                           centerY + iconSize * 0.5f },
                         m_icon, content, scale);
        labelLeft = iconLeft + iconSize + 6.0f * scale;
    }

    if (!m_label.empty())
    {
        const gfx::Rect labelRect{ labelLeft, m_bounds.top, m_bounds.right - padding,
                                   m_bounds.bottom };
        gfx::TextStyle style = theme.bodyStyle;
        style.color = content;
        text.DrawTextLeft(renderer, labelRect, 0.0f, m_label, style);
    }
}

CheckBox::CheckBox(WidgetId id, const gfx::Rect& row, std::wstring_view label) noexcept
    : Widget(id, row), m_label(label)
{
}

CheckBox& CheckBox::SetChecked(bool checked) noexcept
{
    m_checked = checked;
    return *this;
}

CheckBox& CheckBox::SetEnabled(bool enabled) noexcept
{
    Widget::SetEnabled(enabled);
    return *this;
}

bool CheckBox::HitTest(float x, float y) const noexcept
{
    return m_enabled && m_bounds.Contains(x, y);
}

WidgetId CheckBox::HitTest(float x, float y, const UiState&) const noexcept
{
    return HitTest(x, y) ? m_id : kNoWidget;
}

bool CheckBox::HandlesKey(unsigned key) const noexcept
{
    return m_enabled && IsControlActivationKey(key);
}

bool CheckBox::OnKey(const KeyInput& in)
{
    return HandlesKey(in.key);
}

void CheckBox::Draw(const WidgetDrawContext& context) const
{
    Draw(context.renderer, context.text, context.state, context.theme, context.scale);
}

void CheckBox::Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const UiState& state,
                    const Theme& theme, float scale) const
{
    const ControlState st = QueryControl(state, m_id, m_enabled);
    DrawCheckbox(renderer, text, m_bounds, m_label, m_checked, st.hovered, st.focused, scale, theme,
                 m_enabled);
}

Slider::Slider(WidgetId id, const gfx::Rect& row, std::wstring_view label) noexcept
    : Widget(id, row), m_label(label)
{
}

Slider& Slider::SetValue(std::wstring_view text, float position) noexcept
{
    m_value = text;
    m_position = position;
    return *this;
}

Slider& Slider::SetDragging(bool dragging) noexcept
{
    m_dragging = dragging;
    return *this;
}

Slider& Slider::SetEnabled(bool enabled) noexcept
{
    Widget::SetEnabled(enabled);
    return *this;
}

bool Slider::HitTest(float x, float y) const noexcept
{
    return m_enabled && m_bounds.Contains(x, y);
}

WidgetId Slider::HitTest(float x, float y, const UiState&) const noexcept
{
    return HitTest(x, y) ? m_id : kNoWidget;
}

bool Slider::HandlesKey(unsigned key) const noexcept
{
    return m_enabled && IsSliderAdjustKey(key);
}

bool Slider::OnKey(const KeyInput& in)
{
    return HandlesKey(in.key);
}

float Slider::Adjust(unsigned key, float value, bool fine) const noexcept
{
    return m_enabled ? AdjustSliderValue(key, value, fine) : value;
}

void Slider::Draw(const WidgetDrawContext& context) const
{
    Draw(context.renderer, context.text, context.state, context.theme, context.scale);
}

void Slider::Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const UiState& state,
                  const Theme& theme, float scale) const
{
    const ControlState st = QueryControl(state, m_id, m_enabled);
    DrawSlider(renderer, text, m_bounds, m_label, m_value, m_position, st.hovered,
               st.pressed || m_dragging, scale, theme, m_enabled);
    if (st.focused)
    {
        DrawFocusRing(renderer, m_bounds, 4.0f * scale, scale, theme);
    }
}

void DrawSlider(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const gfx::Rect& row,
                std::wstring_view label, std::wstring_view value, float position, bool hovered,
                bool active, float scale, const Theme& theme, bool enabled)
{
    const gfx::Rect labelRow{ row.left, row.top, row.right, row.top + 24.0f * scale };
    const gfx::Rect valueRow{ row.left, row.top, row.right, row.top + 24.0f * scale };

    gfx::TextStyle labelStyle = theme.bodyStyle;
    labelStyle.color = hovered || active ? theme.textPrimary : theme.textSecondary;
    if (!enabled)
    {
        labelStyle.color = theme.textSecondary;
        labelStyle.color.a *= 0.5f;
    }
    text.DrawTextLeft(renderer, labelRow, 2.0f * scale, label, labelStyle);

    gfx::TextStyle valueStyle = theme.captionStyle;
    if (!enabled)
    {
        valueStyle.color.a *= 0.5f;
    }
    text.DrawTextRight(renderer, valueRow, 2.0f * scale, value, valueStyle);

    const gfx::Rect track = layout::SliderTrack(row, scale);
    gfx::Color trackColor = theme.track;
    gfx::Color fillColor = theme.accent;
    gfx::Color thumbColor = theme.thumb;
    if (!enabled)
    {
        trackColor.a *= 0.5f;
        fillColor.a *= 0.4f;
        thumbColor.a *= 0.5f;
    }
    renderer.FillRoundedRect(track, track.Height() * 0.5f, trackColor);

    const float clamped = std::clamp(position, 0.0f, 1.0f);
    const float fillRight = track.left + track.Width() * clamped;
    if (fillRight > track.left)
    {
        renderer.FillRoundedRect({ track.left, track.top, fillRight, track.bottom },
                                 track.Height() * 0.5f, fillColor);
    }

    const float thumbRadius = 7.0f * scale;
    const float thumbX = std::clamp(fillRight, track.left + thumbRadius,
                                    std::max(track.right - thumbRadius, track.left + thumbRadius));
    const float centerY = (track.top + track.bottom) * 0.5f;
    const gfx::Rect thumbRect{ thumbX - thumbRadius, centerY - thumbRadius,
                               thumbX + thumbRadius, centerY + thumbRadius };
    if (enabled && (active || hovered))
    {
        const float halo = thumbRadius + 4.0f * scale;
        renderer.FillRoundedRect({ thumbX - halo, centerY - halo, thumbX + halo, centerY + halo },
                                 halo, { theme.accent.r, theme.accent.g, theme.accent.b, 0.25f });
    }
    renderer.FillRoundedRect(thumbRect, thumbRadius, thumbColor);
}

void DrawComboBox(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const gfx::Rect& row,
                  std::wstring_view label, std::wstring_view value, bool hovered,
                  bool pressed, bool open, bool focused, float scale, const Theme& theme)
{
    const gfx::Rect control = layout::ComboControl(row, scale);
    const float radius = 4.0f * scale;
    const bool active = hovered || pressed || open;

    gfx::Color fill = theme.panelRaised;
    if (open || pressed)
    {
        fill = theme.controlPressed;
    }
    else if (hovered)
    {
        fill = theme.controlHover;
    }
    renderer.FillRoundedRect(control, radius, fill);

    gfx::Color border = theme.border;
    if (open || pressed)
    {
        border = theme.accent;
    }
    else if (focused && theme.showFocusRing)
    {
        border = theme.focusRing;
    }
    else if (hovered)
    {
        border = theme.textSecondary;
    }
    renderer.StrokeRoundedRect(control, radius, std::max(1.0f, scale), border);

    const float inset = 10.0f * scale;
    const float arrowSlot = 20.0f * scale;
    const gfx::Rect labelRect{ control.left + inset, control.top,
                               control.right - inset - arrowSlot, control.bottom };
    gfx::TextStyle labelStyle = theme.bodyStyle;
    labelStyle.color = active ? theme.textPrimary : theme.textSecondary;
    text.DrawTextLeft(renderer, labelRect, 0.0f, label, labelStyle);

    gfx::TextStyle valueStyle = theme.bodyStyle;
    valueStyle.color = theme.textPrimary;
    text.DrawTextRight(renderer, labelRect, 0.0f, value, valueStyle);

    const gfx::Rect arrowRect{ control.right - inset - arrowSlot, control.top,
                               control.right - inset, control.bottom };
    gfx::TextStyle arrowStyle = theme.captionStyle;
    arrowStyle.color = active ? theme.textPrimary : theme.textSecondary;
    text.DrawTextRight(renderer, arrowRect, 2.0f * scale, L"▼", arrowStyle);
}

void DrawCheckbox(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const gfx::Rect& row,
                  std::wstring_view label, bool checked, bool hovered, bool focused,
                  float scale, const Theme& theme, bool enabled)
{
    const gfx::Rect box = layout::CheckBox(row, scale);
    const float radius = 4.0f * scale;

    gfx::Color fill = checked ? theme.accent : theme.panelRaised;
    gfx::Color border = hovered ? theme.textSecondary : theme.border;
    if (!enabled)
    {
        fill.a *= 0.5f;
        border.a *= 0.5f;
    }
    renderer.FillRoundedRect(box, radius, fill);
    renderer.StrokeRoundedRect(box, radius, std::max(1.0f, scale), border);

    if (checked)
    {
        gfx::TextStyle checkStyle = theme.captionStyle;
        checkStyle.weight = 700;
        checkStyle.color = { 1.0f, 1.0f, 1.0f, enabled ? 1.0f : 0.5f };
        text.DrawTextCentered(renderer, box, L"✓", checkStyle);
    }
    if (enabled && focused && theme.showFocusRing)
    {
        const float inset = 2.0f * scale;
        renderer.StrokeRoundedRect(
            { box.left - inset, box.top - inset, box.right + inset, box.bottom + inset },
            radius + inset, std::max(1.0f, 1.2f * scale), theme.focusRing);
    }

    const gfx::Rect labelRect{ box.right + 10.0f * scale, row.top, row.right, row.bottom };
    gfx::TextStyle labelStyle = theme.bodyStyle;
    labelStyle.color = hovered ? theme.textPrimary : theme.textSecondary;
    if (!enabled)
    {
        labelStyle.color = theme.textSecondary;
        labelStyle.color.a *= 0.5f;
    }
    text.DrawTextLeft(renderer, labelRect, 0.0f, label, labelStyle);
}

void DrawSectionHeader(gfx::UiRenderer& renderer, gfx::TextRenderer& text,
                       const gfx::Rect& bounds, std::wstring_view title, bool expanded,
                       bool hovered, bool pressed, bool focused, float scale,
                       const Theme& theme)
{
    const float hairline = std::max(scale, 1.0f);
    gfx::Color fill = theme.headerBackground;
    if (pressed)
    {
        fill = theme.controlPressed;
    }
    else if (hovered)
    {
        fill = theme.controlHover;
    }
    renderer.FillRect(bounds, fill);
    renderer.FillRect({ bounds.left, bounds.bottom - hairline, bounds.right, bounds.bottom },
                      theme.border);

    if (focused && theme.showFocusRing)
    {
        const float inset = 2.0f * scale;
        renderer.StrokeRoundedRect(
            { bounds.left + inset, bounds.top + inset, bounds.right - inset,
              bounds.bottom - inset },
            3.0f * scale, std::max(1.0f, 1.2f * scale), theme.focusRing);
    }

    gfx::TextStyle titleStyle = theme.titleStyle;
    titleStyle.color = hovered || pressed ? theme.textPrimary : theme.textSecondary;
    const float textInset = layout::kSidePadding * scale;
    text.DrawTextLeft(renderer, bounds, textInset, title, titleStyle);

    const float iconSize = 16.0f * scale;
    const float centerX = bounds.right - textInset - iconSize * 0.5f;
    const float centerY = (bounds.top + bounds.bottom) * 0.5f;
    const gfx::Color iconColor = hovered || pressed ? theme.textPrimary : theme.textSecondary;
    const float barHalf = 5.0f * scale;
    const float barThickness = std::max(1.5f * scale, 1.0f);
    renderer.FillRect(
        { centerX - barHalf, centerY - barThickness * 0.5f, centerX + barHalf,
          centerY + barThickness * 0.5f },
        iconColor);
    if (!expanded)
    {
        renderer.FillRect(
            { centerX - barThickness * 0.5f, centerY - barHalf,
              centerX + barThickness * 0.5f, centerY + barHalf },
            iconColor);
    }
}

void DrawCheckerboard(gfx::UiRenderer& renderer, const gfx::Rect& bounds, float cellSize)
{    if (bounds.IsEmpty() || cellSize <= 0.0f)
    {
        return;
    }
    const gfx::Color light{ 0.36f, 0.36f, 0.38f, 1.0f };
    const gfx::Color dark{ 0.24f, 0.24f, 0.26f, 1.0f };
    const int columns = static_cast<int>(std::ceil(bounds.Width() / cellSize));
    const int rows = static_cast<int>(std::ceil(bounds.Height() / cellSize));
    for (int row = 0; row < rows; ++row)
    {
        for (int column = 0; column < columns; ++column)
        {
            const float left = bounds.left + static_cast<float>(column) * cellSize;
            const float top = bounds.top + static_cast<float>(row) * cellSize;
            const gfx::Rect cell{ left, top,
                                  std::min(left + cellSize, bounds.right),
                                  std::min(top + cellSize, bounds.bottom) };
            renderer.FillRect(cell, (row + column) % 2 == 0 ? light : dark);
        }
    }
}

void DrawFocusRing(gfx::UiRenderer& renderer, const gfx::Rect& bounds, float radius, float scale,
                   const Theme& theme)
{
    if (!theme.showFocusRing)
    {
        return;
    }
    const float inset = 2.0f * scale;
    const gfx::Rect ring{ bounds.left - inset, bounds.top - inset, bounds.right + inset,
                          bounds.bottom + inset };
    renderer.StrokeRoundedRect(ring, radius + inset, std::max(1.0f, 1.2f * scale),
                               theme.focusRing);
}

gfx::Color InteractionBackground(const UiState& state, WidgetId id, gfx::Color idle,
                                 const Theme& theme)
{
    if (state.IsPressed(id))
    {
        return theme.controlPressed;
    }
    if (state.IsHovered(id))
    {
        return theme.controlHover;
    }
    return idle;
}

void DrawColorSwatch(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const gfx::Rect& row,
                     std::wstring_view label, const gfx::Color& color, bool hovered,
                     bool focused, float scale, const Theme& theme)
{
    const gfx::Rect swatch = layout::ColorSwatch(row, scale);
    const float radius = 3.0f * scale;

    DrawCheckerboard(renderer, swatch, 5.0f * scale);
    renderer.FillRoundedRect(swatch, radius, color);
    renderer.StrokeRoundedRect(swatch, radius, std::max(1.0f, scale),
                               hovered ? theme.textSecondary : theme.border);

    if (focused && theme.showFocusRing)
    {
        const float inset = 2.0f * scale;
        renderer.StrokeRoundedRect(
            { swatch.left - inset, swatch.top - inset, swatch.right + inset,
              swatch.bottom + inset },
            radius + inset, std::max(1.0f, 1.2f * scale), theme.focusRing);
    }

    gfx::TextStyle labelStyle = theme.bodyStyle;
    labelStyle.color = hovered ? theme.textPrimary : theme.textSecondary;
    text.DrawTextLeft(renderer, row, 2.0f * scale, label, labelStyle);

    const std::wstring alpha =
        std::format(L"{:.0f}%", static_cast<double>(std::clamp(color.a, 0.0f, 1.0f)) * 100.0);
    const gfx::Rect valueRow{ row.left, swatch.top, swatch.left - 10.0f * scale, swatch.bottom };
    text.DrawTextRight(renderer, valueRow, 0.0f, alpha, theme.captionStyle);
}

void DrawColorChip(gfx::UiRenderer& renderer, const gfx::Rect& bounds, const gfx::Color& color,
                   bool hovered, bool selected, bool focused, float scale, const Theme& theme)
{
    if (bounds.IsEmpty())
    {
        return;
    }
    const float radius = 3.0f * scale;
    DrawCheckerboard(renderer, bounds, 5.0f * scale);
    renderer.FillRoundedRect(bounds, radius, color);

    gfx::Color border = theme.border;
    float thickness = std::max(1.0f, scale);
    if (selected)
    {
        border = theme.accent;
        thickness = std::max(1.5f * scale, 1.0f);
    }
    else if (hovered)
    {
        border = theme.textSecondary;
    }
    renderer.StrokeRoundedRect(bounds, radius, thickness, border);

    if (focused)
    {
        DrawFocusRing(renderer, bounds, radius, scale, theme);
    }
}

void DrawColorSwapButton(gfx::UiRenderer& renderer, const gfx::Rect& bounds, bool hovered,
                         bool pressed, bool focused, float scale, const Theme& theme)
{
    if (bounds.IsEmpty())
    {
        return;
    }
    const float radius = 4.0f * scale;
    if (pressed)
    {
        renderer.FillRoundedRect(bounds, radius, theme.controlPressed);
    }
    else if (hovered)
    {
        renderer.FillRoundedRect(bounds, radius, theme.controlHover);
    }
    if (focused)
    {
        DrawFocusRing(renderer, bounds, radius, scale, theme);
    }

    const float size = std::min(bounds.Width(), bounds.Height());
    const float left = bounds.left + (bounds.Width() - size) * 0.5f;
    const float top = bounds.top + (bounds.Height() - size) * 0.5f;
    const auto box = [&](float x0, float y0, float x1, float y1) {
        return gfx::Rect{ left + x0 * size, top + y0 * size, left + x1 * size,
                          top + y1 * size };
    };
    const auto dash = [&](float cx, float cy, float length, float angle) {
        const float thickness = std::max(1.5f * scale, 1.0f);
        renderer.FillRotatedRoundRect(
            { cx - length * 0.5f, cy - thickness * 0.5f, cx + length * 0.5f,
              cy + thickness * 0.5f },
            angle, thickness * 0.5f, theme.textSecondary);
    };

    const gfx::Color color = hovered || pressed ? theme.textPrimary : theme.textSecondary;
    // 上箭头向右、下箭头向左：两笔杆 + 各两笔斜箭头。
    renderer.FillRect(box(0.18f, 0.33f, 0.76f, 0.40f), color);
    renderer.FillRect(box(0.24f, 0.60f, 0.82f, 0.67f), color);
    const float head = 0.20f * size;
    dash(left + 0.66f * size, top + 0.25f * size, head, 0.785f);
    dash(left + 0.66f * size, top + 0.48f * size, head, -0.785f);
    dash(left + 0.34f * size, top + 0.52f * size, head, -0.785f);
    dash(left + 0.34f * size, top + 0.75f * size, head, 0.785f);
}

void DrawScrollbar(gfx::UiRenderer& renderer, const ScrollView& scroll, bool hovered,
                   bool dragging, const Theme& theme)
{
    if (!scroll.IsScrollable())
    {
        return;
    }
    const gfx::Rect& track = scroll.Track();
    const gfx::Rect thumb = scroll.Thumb();
    if (track.IsEmpty() || thumb.IsEmpty())
    {
        return;
    }

    const float radius = track.Width() * 0.5f;
    renderer.FillRoundedRect(track, radius, theme.scrollTrack);

    gfx::Color thumbColor = theme.border;
    if (dragging)
    {
        thumbColor = theme.accent;
    }
    else if (hovered)
    {
        thumbColor = theme.textSecondary;
    }
    renderer.FillRoundedRect(thumb, radius, thumbColor);
}

gfx::Rect TextFieldCaretBounds(gfx::TextRenderer& text, const TextField& field,
                               const gfx::Rect& bounds, float scale, const Theme& theme)
{
    if (bounds.IsEmpty())
    {
        return {};
    }
    const float inset = layout::kTextFieldInset * scale;
    const gfx::Rect inner{ bounds.left + inset, bounds.top, bounds.right - inset,
                           bounds.bottom };
    if (inner.Width() <= 0.0f)
    {
        return {};
    }

    const gfx::TextStyle style = theme.bodyStyle;
    const float compositionWidth =
        field.IsComposing() ? text.MeasureWidth(field.Composition(), style) : 0.0f;
    field.EnsureVisible(inner.Width(), text, style, compositionWidth);
    const float lineHeight = std::max(text.LineHeight(style), 1.0f);
    const float lineTop = inner.top + (inner.Height() - lineHeight) * 0.5f;
    const int index = field.IsComposing() ? field.SelectionStart() : field.Caret();
    const float x = inner.left - field.ScrollX() +
                    text.MeasureWidth(
                        std::wstring_view(field.Text()).substr(0, static_cast<size_t>(index)),
                        style);
    field.SetCaretPoint(x, lineTop);
    return { x, lineTop, x + 1.0f, lineTop + lineHeight };
}

void DrawTextField(gfx::UiRenderer& renderer, gfx::TextRenderer& text, TextField& field,
                   const gfx::Rect& bounds, float scale, bool focused, bool caretVisible,
                   const Theme& theme, const gfx::Rect* clip)
{
    const gfx::Rect area = clip != nullptr ? Intersect(bounds, *clip) : bounds;
    if (area.IsEmpty())
    {
        return;
    }

    const float radius = 4.0f * scale;
    renderer.PushClip(area);
    renderer.FillRoundedRect(bounds, radius, theme.panelRaised);
    renderer.StrokeRoundedRect(bounds, radius, std::max(1.0f, scale),
                               focused ? theme.accent : theme.border);

    const float inset = layout::kTextFieldInset * scale;
    const gfx::Rect inner{ bounds.left + inset, bounds.top, bounds.right - inset,
                           bounds.bottom };
    if (inner.Width() <= 0.0f)
    {
        renderer.PopClip();
        return;
    }

    gfx::TextStyle style = theme.bodyStyle;
    style.color = theme.textPrimary;
    const bool composing = field.IsComposing();
    const float compositionWidth =
        composing ? text.MeasureWidth(field.Composition(), style) : 0.0f;
    field.EnsureVisible(inner.Width(), text, style, compositionWidth);

    renderer.PushClip(inner);

    const float lineHeight = text.LineHeight(style);
    const float lineTop = inner.top + (inner.Height() - lineHeight) * 0.5f;
    const float baseline = lineTop + text.Ascent(style);
    const float textLeft = inner.left - field.ScrollX();

    const auto prefixWidth = [&](int index) {
        return text.MeasureWidth(
            std::wstring_view(field.Text()).substr(0, static_cast<size_t>(index)), style);
    };

    if (field.HasSelection())
    {
        const float x0 = textLeft + prefixWidth(field.SelectionStart());
        const float x1 = textLeft + prefixWidth(field.SelectionEnd());
        if (x1 > x0)
        {
            renderer.FillRect({ x0, lineTop, x1, lineTop + lineHeight }, theme.textSelection);
        }
    }

    float caretX = textLeft + prefixWidth(field.Caret());
    if (composing)
    {
        // 组合串替换选区显示：前缀 + 组合串（带下划线）+ 后缀，正文此时还没改。
        const std::wstring_view value = field.Text();
        const int start = field.SelectionStart();
        const int end = field.SelectionEnd();
        const float compositionLeft = textLeft + prefixWidth(start);
        text.DrawText(renderer, textLeft, baseline,
                      value.substr(0, static_cast<size_t>(start)), style);
        const float compositionRight =
            text.DrawText(renderer, compositionLeft, baseline, field.Composition(), style);
        text.DrawText(renderer, compositionRight, baseline,
                      value.substr(static_cast<size_t>(end)), style);

        const float underline = std::max(1.0f, scale);
        renderer.FillRect({ compositionLeft, lineTop + lineHeight - underline,
                            compositionRight, lineTop + lineHeight },
                          theme.accent);
        caretX = compositionRight;
        // 候选窗贴着组合串起点，而不是正文光标处。
        field.SetCaretPoint(compositionLeft, lineTop);
    }
    else
    {
        text.DrawText(renderer, textLeft, baseline, field.Text(), style);
        field.SetCaretPoint(caretX, lineTop);
    }

    if (focused && (caretVisible || composing))
    {
        const float x = std::round(caretX);
        renderer.FillRect(
            { x, lineTop, x + std::max(1.5f * scale, 1.0f), lineTop + lineHeight },
            theme.accent);
    }

    // area 与 inner 各压入一层，退出时按相反顺序逐层恢复。
    renderer.PopClip();
    renderer.PopClip();
}

void DrawToolbarIcon(gfx::UiRenderer& renderer, gfx::TextRenderer& text,
                     const gfx::Rect& bounds, ToolbarIcon icon, float scale,
                     const gfx::Color& color)
{
    const float size = std::min(bounds.Width(), bounds.Height());
    if (size <= 0.0f)
    {
        return;
    }

    const float left = bounds.left + (bounds.Width() - size) * 0.5f;
    const float top = bounds.top + (bounds.Height() - size) * 0.5f;
    const float stroke = std::max(1.0f, 1.3f * scale);
    const auto box = [&](float x0, float y0, float x1, float y1) {
        return gfx::Rect{ left + x0 * size, top + y0 * size, left + x1 * size,
                          top + y1 * size };
    };
    const auto bar = [&](float x0, float y0, float x1, float y1) {
        renderer.FillRect(box(x0, y0, x1, y1), color);
    };
    const auto outline = [&](float x0, float y0, float x1, float y1, float radius) {
        const gfx::Rect rect = box(x0, y0, x1, y1);
        renderer.StrokeRoundedRect(rect, radius * size, stroke, color);
    };

    switch (icon)
    {
    case ToolbarIcon::New:
        outline(0.2f, 0.12f, 0.8f, 0.88f, 0.06f);
        bar(0.36f, 0.46f, 0.64f, 0.54f);
        bar(0.46f, 0.36f, 0.54f, 0.64f);
        break;
    case ToolbarIcon::Open:
        bar(0.12f, 0.22f, 0.48f, 0.34f);
        outline(0.1f, 0.32f, 0.9f, 0.82f, 0.06f);
        break;
    case ToolbarIcon::Save:
        outline(0.16f, 0.12f, 0.84f, 0.88f, 0.05f);
        bar(0.3f, 0.12f, 0.7f, 0.36f);
        outline(0.3f, 0.56f, 0.7f, 0.88f, 0.03f);
        break;
    case ToolbarIcon::Undo:
        bar(0.26f, 0.3f, 0.78f, 0.38f);
        bar(0.26f, 0.3f, 0.34f, 0.62f);
        bar(0.26f, 0.54f, 0.64f, 0.62f);
        break;
    case ToolbarIcon::Redo:
        bar(0.22f, 0.3f, 0.74f, 0.38f);
        bar(0.66f, 0.3f, 0.74f, 0.62f);
        bar(0.36f, 0.54f, 0.74f, 0.62f);
        break;
    case ToolbarIcon::Grid:
        outline(0.12f, 0.12f, 0.46f, 0.46f, 0.03f);
        outline(0.54f, 0.12f, 0.88f, 0.46f, 0.03f);
        outline(0.12f, 0.54f, 0.46f, 0.88f, 0.03f);
        outline(0.54f, 0.54f, 0.88f, 0.88f, 0.03f);
        break;
    case ToolbarIcon::ZoomIn:
    case ToolbarIcon::ZoomOut:
        outline(0.14f, 0.12f, 0.66f, 0.64f, 0.26f);
        bar(0.58f, 0.6f, 0.86f, 0.7f);
        bar(0.3f, 0.34f, 0.5f, 0.42f);
        if (icon == ToolbarIcon::ZoomIn)
        {
            bar(0.36f, 0.28f, 0.44f, 0.48f);
        }
        break;
    case ToolbarIcon::FitView:
        bar(0.12f, 0.12f, 0.34f, 0.2f);
        bar(0.12f, 0.12f, 0.2f, 0.34f);
        bar(0.66f, 0.12f, 0.88f, 0.2f);
        bar(0.8f, 0.12f, 0.88f, 0.34f);
        bar(0.12f, 0.8f, 0.34f, 0.88f);
        bar(0.12f, 0.66f, 0.2f, 0.88f);
        bar(0.66f, 0.8f, 0.88f, 0.88f);
        bar(0.8f, 0.66f, 0.88f, 0.88f);
        break;
    case ToolbarIcon::ActualSize:
    {
        gfx::TextStyle style;
        style.size = 10.0f;
        style.color = color;
        text.DrawTextCentered(renderer, bounds, L"1:1", style);
        break;
    }
    }
}

} // namespace ui
