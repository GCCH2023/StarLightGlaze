#include "ui/ComboBox.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Key.h"
#include "ui/Theme.h"

#include <algorithm>
#include <utility>

namespace ui
{

void ComboBox::Configure(Callbacks callbacks)
{
    m_callbacks = std::move(callbacks);
}

void ComboBox::SetItems(std::vector<std::wstring> items)
{
    m_items = std::move(items);
    Close();
    if (m_items.empty())
    {
        m_selected = 0;
    }
    else
    {
        m_selected = std::clamp(m_selected, 0, static_cast<int>(m_items.size()) - 1);
    }
}

void ComboBox::SetSelected(int index)
{
    if (m_items.empty())
    {
        m_selected = 0;
        return;
    }
    m_selected = std::clamp(index, 0, static_cast<int>(m_items.size()) - 1);
}

std::wstring_view ComboBox::SelectedText() const noexcept
{
    if (m_selected < 0 || m_selected >= static_cast<int>(m_items.size()))
    {
        return {};
    }
    return m_items[static_cast<size_t>(m_selected)];
}

void ComboBox::Open(const gfx::Rect& control, float scale, const Theme& theme,
                    gfx::ITextRenderer& text, const gfx::Rect& windowBounds)
{
    if (m_items.empty())
    {
        return;
    }

    const bool wasOpen = m_open;
    const int hovered = m_hoveredItem;
    std::vector<MenuEntry> entries;
    entries.reserve(m_items.size());
    for (size_t i = 0; i < m_items.size(); ++i)
    {
        MenuEntry entry;
        entry.label = m_items[i];
        entry.command = static_cast<int>(i);
        entry.checked = static_cast<int>(i) == m_selected;
        entries.push_back(std::move(entry));
    }

    SetBounds(control);
    const float dipScale = scale > 0.0f ? scale : 1.0f;
    const float maxHeight = windowBounds.Height() / dipScale * 0.6f;
    m_popup.Layout(control, std::move(entries), dipScale, theme, text, windowBounds,
                   MenuAnchor::Below, control.Width() / dipScale, maxHeight);
    m_hoveredItem = wasOpen ? std::min(hovered, static_cast<int>(m_items.size()) - 1)
                            : m_selected;
    if (!wasOpen)
    {
        m_popup.RevealItem(m_hoveredItem);
    }
    m_open = true;
    if (!wasOpen)
    {
        RequestInvalidate();
    }
}

void ComboBox::Close()
{
    const bool wasOpen = m_open;
    const bool captured = HasPointerCapture();
    m_pressedItem = -1;
    m_hoveredItem = -1;
    m_open = false;
    m_popup.Clear();
    if (captured)
    {
        ReleaseCapture();
    }
    if (wasOpen)
    {
        RequestInvalidate();
    }
}

ComboInputResult ComboBox::PointerDown(float x, float y)
{
    if (!m_open)
    {
        return ComboInputResult::Ignore;
    }
    const int item = HitTestItem(x, y);
    if (item >= 0)
    {
        m_pressedItem = item;
        m_hoveredItem = item;
        if (m_callbacks.capture)
        {
            m_callbacks.capture(true);
        }
    }
    else
    {
        Close();
    }
    RequestInvalidate();
    return ComboInputResult::Handled;
}

ComboInputResult ComboBox::PointerMove(float x, float y)
{
    if (!m_open)
    {
        return ComboInputResult::Ignore;
    }
    const int item = HitTestItem(x, y);
    if (item != m_hoveredItem)
    {
        m_hoveredItem = item;
        RequestInvalidate();
    }
    return ComboInputResult::Handled;
}

ComboInputResult ComboBox::PointerUp(float x, float y)
{
    if (!m_open)
    {
        return ComboInputResult::Ignore;
    }
    if (m_pressedItem >= 0)
    {
        const int pressed = m_pressedItem;
        const int hit = HitTestItem(x, y);
        SelectAndClose(pressed == hit ? hit : -1);
    }
    return ComboInputResult::Handled;
}

void ComboBox::PointerLeave()
{
    if (m_hoveredItem != -1)
    {
        m_hoveredItem = -1;
        RequestInvalidate();
    }
}

void ComboBox::OnPointerCancel()
{
    if (m_pressedItem >= 0)
    {
        m_pressedItem = -1;
        RequestInvalidate();
    }
}

ComboInputResult ComboBox::HandleKey(unsigned keyCode)
{
    if (!m_open)
    {
        return ComboInputResult::Ignore;
    }
    switch (keyCode)
    {
    case key::Escape:
    case key::Left:
    case key::Tab:
        Close();
        return ComboInputResult::Handled;
    case key::Up:
    case key::Down:
        MoveHover(keyCode == key::Up ? -1 : 1);
        return ComboInputResult::Handled;
    case key::Enter:
    case key::Space:
        SelectAndClose(m_hoveredItem);
        return ComboInputResult::Handled;
    default:
        return ComboInputResult::Ignore;
    }
}

void ComboBox::ScrollByItems(int items)
{
    const float before = m_popup.Scroll();
    m_popup.ScrollByItems(items);
    if (m_popup.Scroll() != before)
    {
        RequestInvalidate();
    }
}

void ComboBox::Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme) const
{
    if (m_open)
    {
        m_popup.Draw(renderer, text, theme, m_hoveredItem, m_pressedItem);
    }
}

void ComboBox::RequestInvalidate() const
{
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

void ComboBox::ReleaseCapture()
{
    if (m_callbacks.capture)
    {
        m_callbacks.capture(false);
    }
}

void ComboBox::SelectAndClose(int index)
{
    const bool wasOpen = m_open;
    const bool captured = HasPointerCapture();
    m_pressedItem = -1;
    m_hoveredItem = -1;
    m_open = false;
    m_popup.Clear();
    if (captured)
    {
        ReleaseCapture();
    }
    if (index >= 0)
    {
        SetSelected(index);
        if (m_callbacks.select)
        {
            m_callbacks.select(index);
        }
    }
    if (wasOpen)
    {
        RequestInvalidate();
    }
}

void ComboBox::MoveHover(int direction)
{
    const auto& entries = m_popup.Entries();
    const int count = static_cast<int>(entries.size());
    if (count == 0)
    {
        return;
    }
    int index = m_hoveredItem;
    for (int step = 0; step < count; ++step)
    {
        index = direction > 0 ? (index + 1) % count : (index <= 0 ? count - 1 : index - 1);
        if (!entries[static_cast<size_t>(index)].separator &&
            entries[static_cast<size_t>(index)].enabled)
        {
            m_hoveredItem = index;
            m_popup.RevealItem(index);
            RequestInvalidate();
            return;
        }
    }
}

CursorKind ComboBox::CursorAt(float x, float y) const
{
    // 条目手型，背景箭头；是否落在弹层内由 PopupCursorAt 判断。
    if (!m_open)
    {
        return CursorKind::Arrow;
    }
    return HitTestItem(x, y) >= 0 ? CursorKind::Hand : CursorKind::Arrow;
}

std::optional<CursorKind> ComboBox::PopupCursorAt(float x, float y) const
{
    if (!m_open || !m_popup.Bounds().Contains(x, y))
    {
        return std::nullopt;
    }
    return CursorAt(x, y);
}

void ComboBox::Draw(const WidgetDrawContext& context) const
{
    Draw(context.renderer, context.text, context.theme);
}

} // namespace ui
