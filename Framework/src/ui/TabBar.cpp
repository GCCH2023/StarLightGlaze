#include "ui/TabBar.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Theme.h"

#include <algorithm>
#include <utility>

namespace ui
{

void TabBar::SetItems(std::vector<TabItem> items)
{
    m_items = std::move(items);
    m_tabs.clear();
    m_selected = m_items.empty() ? 0 : std::clamp(m_selected, 0, Count() - 1);
}

void TabBar::SetSelected(int index)
{
    if (index < 0 || index >= Count() || !m_items[static_cast<size_t>(index)].enabled)
    {
        return;
    }
    m_selected = index;
}

std::wstring_view TabBar::SelectedTitle() const noexcept
{
    if (m_selected < 0 || m_selected >= Count())
    {
        return {};
    }
    return m_items[static_cast<size_t>(m_selected)].title;
}

void TabBar::SetMinTabWidth(float width)
{
    m_minTabWidth = std::max(0.0f, width);
}

void TabBar::Layout(const gfx::Rect& bounds, float scale)
{
    m_bounds = bounds;
    m_scale = scale > 0.0f ? scale : 1.0f;
    m_tabs.clear();
    m_tabWidth = 0.0f;
    m_contentWidth = 0.0f;
    const int count = Count();
    if (count <= 0 || bounds.IsEmpty())
    {
        m_offset = 0.0f;
        return;
    }

    // 等分放得下就铺满整条；放不下才退到最小宽度并允许横向滚动，
    // 这样标签少时没有多余滚动，多时也不会把标题压成一条竖线。
    const float available = bounds.Width();
    const float evenWidth = available / static_cast<float>(count);
    const float width = m_minTabWidth > 0.0f ? std::max(evenWidth, m_minTabWidth) : evenWidth;
    m_tabWidth = width;
    m_contentWidth = width * static_cast<float>(count);
    const bool scrollable = m_contentWidth > available + 0.5f;
    m_offset = scrollable ? std::clamp(m_offset, 0.0f, m_contentWidth - available) : 0.0f;

    for (int index = 0; index < count; ++index)
    {
        const float left = bounds.left - m_offset + width * static_cast<float>(index);
        // 不滚动时最后一个标签贴着右边界，避免等分累积误差留下缝隙。
        const float right = !scrollable && index + 1 == count ? bounds.right : left + width;
        m_tabs.push_back({ left, bounds.top, right, bounds.bottom });
    }
}

void TabBar::ScrollBy(float delta)
{
    const float maxOffset = std::max(0.0f, m_contentWidth - m_bounds.Width());
    if (maxOffset <= 0.0f)
    {
        return;
    }
    m_offset = std::clamp(m_offset + delta, 0.0f, maxOffset);
    Layout(m_bounds, m_scale);
}

void TabBar::EnsureVisible(int index)
{
    if (index < 0 || index >= static_cast<int>(m_tabs.size()) || m_bounds.IsEmpty())
    {
        return;
    }
    const gfx::Rect& tab = m_tabs[static_cast<size_t>(index)];
    const float margin = 2.0f * m_scale;
    float target = m_offset;
    if (tab.left - margin < m_bounds.left)
    {
        target -= m_bounds.left - (tab.left - margin);
    }
    else if (tab.right + margin > m_bounds.right)
    {
        target += (tab.right + margin) - m_bounds.right;
    }
    const float maxOffset = std::max(0.0f, m_contentWidth - m_bounds.Width());
    target = std::clamp(target, 0.0f, maxOffset);
    if (target != m_offset)
    {
        m_offset = target;
        Layout(m_bounds, m_scale);
    }
}

gfx::Rect TabBar::TabBounds(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_tabs.size()))
    {
        return {};
    }
    return m_tabs[static_cast<size_t>(index)];
}

int TabBar::HitTest(float x, float y) const
{
    if (m_tabs.size() != m_items.size() || !m_bounds.Contains(x, y))
    {
        return -1;
    }
    for (size_t index = 0; index < m_tabs.size(); ++index)
    {
        if (m_tabs[index].Contains(x, y))
        {
            return static_cast<int>(index);
        }
    }
    return -1;
}

int TabBar::HitTestEnabled(float x, float y) const
{
    const int index = HitTest(x, y);
    return index >= 0 && m_items[static_cast<size_t>(index)].enabled ? index : -1;
}

gfx::Rect TabBar::CloseBounds(int index) const
{
    if (index < 0 || index >= static_cast<int>(m_tabs.size()) ||
        !m_items[static_cast<size_t>(index)].closable)
    {
        return {};
    }
    const gfx::Rect& tab = m_tabs[static_cast<size_t>(index)];
    const float size = 18.0f * m_scale;
    const float centerY = (tab.top + tab.bottom) * 0.5f;
    return { tab.right - 8.0f * m_scale - size, centerY - size * 0.5f,
             tab.right - 8.0f * m_scale, centerY + size * 0.5f };
}

int TabBar::HitTestClose(float x, float y) const
{
    // 横向滚动后标签可能伸到可视区外，指针不在标签条内的命中一律作废。
    if (!m_bounds.Contains(x, y))
    {
        return -1;
    }
    for (int index = 0; index < static_cast<int>(m_tabs.size()); ++index)
    {
        if (CloseBounds(index).Contains(x, y))
        {
            return index;
        }
    }
    return -1;
}

void TabBar::Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const Theme& theme,
                  int hovered) const
{
    if (m_bounds.IsEmpty() || m_tabs.size() != m_items.size())
    {
        return;
    }

    const float scale = m_scale;
    const float hairline = std::max(1.0f, scale);
    // 底边分隔线让标签条与下方内容分开；选中项再用强调色压线。
    renderer.FillRect({ m_bounds.left, m_bounds.bottom - hairline, m_bounds.right,
                        m_bounds.bottom },
                      theme.border);

    // 横向滚动时标签会伸到可视区之外，统一裁到标签条矩形内。
    renderer.PushClip(m_bounds);
    for (size_t index = 0; index < m_tabs.size(); ++index)
    {
        const TabItem& item = m_items[index];
        const gfx::Rect& tab = m_tabs[index];
        if (tab.right <= m_bounds.left || tab.left >= m_bounds.right)
        {
            continue;
        }
        const bool selected = static_cast<int>(index) == m_selected;

        if (selected)
        {
            renderer.FillRoundedRect(
                { tab.left + 2.0f * scale, tab.top, tab.right - 2.0f * scale,
                  tab.bottom - hairline },
                4.0f * scale, theme.headerBackground);
            renderer.FillRect(
                { tab.left + 8.0f * scale, tab.bottom - 2.0f * scale,
                  tab.right - 8.0f * scale, tab.bottom },
                theme.accent);
        }
        else if (static_cast<int>(index) == hovered && item.enabled)
        {
            renderer.FillRoundedRect(
                { tab.left + 2.0f * scale, tab.top, tab.right - 2.0f * scale,
                  tab.bottom - hairline },
                4.0f * scale, theme.accentSoft);
        }

        gfx::TextStyle style = theme.bodyStyle;
        style.weight = selected ? 600 : 400;
        style.color = selected ? theme.textPrimary : theme.textSecondary;
        if (!item.enabled)
        {
            style.color.a *= 0.45f;
        }
        gfx::Rect textBounds = tab;
        if (item.closable)
        {
            textBounds.right -= 24.0f * scale;
        }
        std::wstring title = item.title;
        const float textWidth = std::max(0.0f, textBounds.Width() - 12.0f * scale);
        while (!title.empty() && text.MeasureWidth(title, style) > textWidth)
        {
            title.pop_back();
        }
        if (title != item.title)
        {
            title += L"…";
        }
        text.DrawTextCentered(renderer, textBounds, title, style);
        if (item.closable)
        {
            gfx::TextStyle closeStyle = theme.bodyStyle;
            closeStyle.color = selected ? theme.textPrimary : theme.textSecondary;
            if (!item.enabled)
            {
                closeStyle.color.a *= 0.45f;
            }
            text.DrawTextCentered(renderer, CloseBounds(static_cast<int>(index)), L"×",
                                  closeStyle);
        }
    }
    renderer.PopClip();
}

} // namespace ui
