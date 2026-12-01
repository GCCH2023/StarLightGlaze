#include "ui/DocumentTabs.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Theme.h"

#include <algorithm>

namespace ui
{

void DocumentTabs::Configure(WidgetId tabBase, WidgetId closeBase, Callbacks callbacks)
{
    m_tabBase = tabBase;
    m_closeBase = closeBase;
    m_callbacks = std::move(callbacks);
}

void DocumentTabs::SetItems(std::vector<TabItem> items)
{
    m_tabs.SetItems(std::move(items));
    if (m_pressed != kNoWidget && TabIndex(m_pressed) < 0 && CloseIndex(m_pressed) < 0)
    {
        CancelPress();
    }
}

void DocumentTabs::SetSelected(int index)
{
    m_tabs.SetSelected(index);
    m_tabs.EnsureVisible(index);
}

void DocumentTabs::SetMinTabWidth(float width)
{
    m_minTabWidth = std::max(0.0f, width);
}

void DocumentTabs::Layout(const gfx::Rect& bounds, float scale)
{
    SetBounds(bounds);
    m_scale = scale > 0.0f ? scale : 1.0f;
    m_tabs.SetMinTabWidth(m_minTabWidth * m_scale);
    m_tabs.Layout(bounds, m_scale);
    m_tabs.EnsureVisible(m_tabs.Selected());
}

WidgetId DocumentTabs::TabId(int index) const
{
    return index >= 0 && index < Count() ? m_tabBase + static_cast<WidgetId>(index) : kNoWidget;
}

WidgetId DocumentTabs::CloseId(int index) const
{
    return index >= 0 && index < Count() ? m_closeBase + static_cast<WidgetId>(index) : kNoWidget;
}

int DocumentTabs::TabIndex(WidgetId id) const
{
    if (id < m_tabBase)
    {
        return -1;
    }
    const WidgetId offset = id - m_tabBase;
    return offset < static_cast<WidgetId>(Count()) ? static_cast<int>(offset) : -1;
}

int DocumentTabs::CloseIndex(WidgetId id) const
{
    if (id < m_closeBase)
    {
        return -1;
    }
    const WidgetId offset = id - m_closeBase;
    return offset < static_cast<WidgetId>(Count()) ? static_cast<int>(offset) : -1;
}

WidgetId DocumentTabs::HitTest(float x, float y, const UiState&) const noexcept
{
    return m_enabled ? HitAt(x, y) : kNoWidget;
}

bool DocumentTabs::OnPointerDown(const PointerInput& in)
{
    if (!m_enabled || in.action != PointerAction::Down)
    {
        return false;
    }
    if (in.button == PointerButton::Right)
    {
        const int tab = m_tabs.HitTestEnabled(in.x, in.y);
        if (tab < 0)
        {
            return false;
        }
        if (m_callbacks.contextRequested)
        {
            m_callbacks.contextRequested(tab, in.x, in.y);
        }
        return true;
    }
    if (in.button != PointerButton::Left)
    {
        return false;
    }

    const WidgetId hit = HitAt(in.x, in.y);
    if (hit == kNoWidget)
    {
        return false;
    }
    m_pressed = hit;
    if (m_callbacks.capture)
    {
        m_callbacks.capture(true);
    }
    Invalidate();
    return true;
}

bool DocumentTabs::OnPointerMove(const PointerInput& in)
{
    if (!m_enabled)
    {
        return false;
    }
    if (in.wheelDelta != 0.0f)
    {
        if (!m_tabs.Bounds().Contains(in.x, in.y))
        {
            return false;
        }
        const float before = m_tabs.TabBounds(0).left;
        m_tabs.ScrollBy(-in.wheelDelta * 120.0f * m_scale);
        if (m_tabs.TabBounds(0).left != before)
        {
            Invalidate();
        }
        return true;
    }
    return m_pressed != kNoWidget || m_tabs.Bounds().Contains(in.x, in.y);
}

void DocumentTabs::OnPointerUp(const PointerInput& in)
{
    if (in.action != PointerAction::Up || in.button != PointerButton::Left ||
        m_pressed == kNoWidget)
    {
        return;
    }

    const WidgetId pressed = m_pressed;
    const WidgetId released = HitAt(in.x, in.y);
    m_pressed = kNoWidget;
    if (m_callbacks.capture)
    {
        m_callbacks.capture(false);
    }
    Invalidate();
    if (pressed != released)
    {
        return;
    }

    if (const int close = CloseIndex(pressed); close >= 0)
    {
        if (m_callbacks.closeRequested)
        {
            m_callbacks.closeRequested(close);
        }
    }
    else if (const int tab = TabIndex(pressed); tab >= 0)
    {
        if (m_callbacks.activated)
        {
            m_callbacks.activated(tab);
        }
    }
}

void DocumentTabs::OnPointerCancel()
{
    CancelPress();
}

void DocumentTabs::Draw(const WidgetDrawContext& context) const
{
    if (m_tabs.Bounds().IsEmpty())
    {
        return;
    }
    context.renderer.FillRect(m_tabs.Bounds(), context.theme.windowBackground);
    int hovered = TabIndex(context.state.Hovered());
    if (hovered < 0)
    {
        hovered = CloseIndex(context.state.Hovered());
    }
    m_tabs.Draw(context.renderer, context.text, context.theme, hovered);
}

WidgetId DocumentTabs::HitAt(float x, float y) const noexcept
{
    if (const int close = m_tabs.HitTestClose(x, y);
        close >= 0 && m_tabs.Items()[static_cast<size_t>(close)].enabled)
    {
        return CloseId(close);
    }
    if (const int tab = m_tabs.HitTestEnabled(x, y); tab >= 0)
    {
        return TabId(tab);
    }
    return kNoWidget;
}

void DocumentTabs::CancelPress()
{
    if (m_pressed == kNoWidget)
    {
        return;
    }
    m_pressed = kNoWidget;
    if (m_callbacks.capture)
    {
        m_callbacks.capture(false);
    }
    Invalidate();
}

void DocumentTabs::Invalidate() const
{
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

} // namespace ui
