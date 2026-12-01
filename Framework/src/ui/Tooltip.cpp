#include "ui/Tooltip.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Theme.h"

#include <algorithm>
#include <utility>

namespace ui
{

void Tooltip::Configure(TextResolver textResolver, Callbacks callbacks)
{
    m_textResolver = std::move(textResolver);
    m_callbacks = std::move(callbacks);
}

void Tooltip::Update(WidgetId target, float x, float y)
{
    m_x = x;
    m_y = y;
    if (target == m_target)
    {
        return;
    }

    StopTimer();
    const bool wasVisible = m_visible;
    m_target = m_textResolver && !m_textResolver(target).empty() ? target : kNoWidget;
    m_visible = false;
    if (wasVisible)
    {
        RequestInvalidate();
    }
    if (m_target != kNoWidget)
    {
        StartTimer();
    }
}

void Tooltip::Reset()
{
    StopTimer();
    const bool wasVisible = m_visible;
    m_target = kNoWidget;
    m_visible = false;
    if (wasVisible)
    {
        RequestInvalidate();
    }
}

void Tooltip::OnTimer(bool suppressed)
{
    if (m_target == kNoWidget || m_visible || suppressed)
    {
        return;
    }
    StopTimer();
    m_visible = true;
    RequestInvalidate();
}

void Tooltip::Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const Theme& theme,
                   const gfx::Rect& clientBounds, float scale, bool suppressed) const
{
    if (!m_visible || m_target == kNoWidget || suppressed || !m_textResolver)
    {
        return;
    }
    const std::wstring value = m_textResolver(m_target);
    if (value.empty())
    {
        return;
    }

    gfx::TextStyle style = theme.captionStyle;
    style.color = theme.textPrimary;

    const float padX = 8.0f * scale;
    const float padY = 5.0f * scale;
    const float width = text.MeasureWidth(value, style) + padX * 2.0f;
    const float height = text.LineHeight(style) + padY * 2.0f;

    float left = m_x + 16.0f * scale;
    float top = m_y + 22.0f * scale;
    left = std::clamp(left, 0.0f, std::max(0.0f, clientBounds.right - width));
    top = std::clamp(top, 0.0f, std::max(0.0f, clientBounds.bottom - height));

    const gfx::Rect bounds{ left, top, left + width, top + height };
    const float radius = 4.0f * scale;
    renderer.FillRoundedRect(
        { bounds.left - scale, bounds.top - scale, bounds.right + scale, bounds.bottom + scale },
        radius + scale, theme.shadow);
    renderer.FillRoundedRect(bounds, radius, theme.menuBackground);
    renderer.StrokeRoundedRect(bounds, radius, std::max(1.0f, scale), theme.border);
    text.DrawTextLeft(renderer, bounds, padX, value, style);
}

void Tooltip::Draw(const WidgetDrawContext& context) const
{
    Draw(context.renderer, context.text, context.theme, context.clientBounds, context.scale,
         false);
}

void Tooltip::StartTimer()
{
    if (m_timerActive || !m_callbacks.startTimer)
    {
        return;
    }
    m_timerActive = true;
    m_callbacks.startTimer(kDelayMs);
}

void Tooltip::StopTimer()
{
    if (!m_timerActive)
    {
        return;
    }
    m_timerActive = false;
    if (m_callbacks.stopTimer)
    {
        m_callbacks.stopTimer();
    }
}

void Tooltip::RequestInvalidate() const
{
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

} // namespace ui
