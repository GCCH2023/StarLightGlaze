#include "ui/SectionStack.h"

#include "ui/LayoutMetrics.h"

namespace ui
{
namespace
{
    // 标题条与内容区之间的固定间距。
    constexpr float kContentGap = 4.0f;
}

void SectionStack::SetItems(std::vector<Item> items)
{
    m_items = std::move(items);
    m_headers.assign(m_items.size(), {});
    m_contents.assign(m_items.size(), {});
}

SectionStack::Item& SectionStack::ItemAt(int index)
{
    return m_items[static_cast<size_t>(index)];
}

const SectionStack::Item& SectionStack::ItemAt(int index) const
{
    return m_items[static_cast<size_t>(index)];
}

bool SectionStack::IsExpanded(int index) const
{
    return index >= 0 && index < Count() && m_items[static_cast<size_t>(index)].expanded;
}

void SectionStack::SetExpanded(int index, bool expanded)
{
    if (index >= 0 && index < Count())
    {
        m_items[static_cast<size_t>(index)].expanded = expanded;
    }
}

float SectionStack::Layout(float left, float right, float top, float scale)
{
    m_headers.assign(m_items.size(), {});
    m_contents.assign(m_items.size(), {});

    float y = top;
    for (size_t index = 0; index < m_items.size(); ++index)
    {
        const Item& item = m_items[index];
        if (index > 0)
        {
            y += item.gapBefore * scale;
        }
        m_headers[index] = { left, y, right, y + layout::kSectionHeader * scale };
        y = m_headers[index].bottom;
        if (item.expanded && item.contentHeight > 0.0f)
        {
            m_contents[index] = { left, y + kContentGap * scale, right,
                                  y + (kContentGap + item.contentHeight) * scale };
            y = m_contents[index].bottom;
        }
    }
    return y;
}

const gfx::Rect& SectionStack::HeaderBounds(int index) const
{
    static const gfx::Rect empty;
    return index >= 0 && index < static_cast<int>(m_headers.size()) ? m_headers[index] : empty;
}

const gfx::Rect& SectionStack::ContentBounds(int index) const
{
    static const gfx::Rect empty;
    return index >= 0 && index < static_cast<int>(m_contents.size()) ? m_contents[index] : empty;
}

int SectionStack::HitHeader(float x, float y) const
{
    for (size_t index = 0; index < m_headers.size(); ++index)
    {
        const gfx::Rect& header = m_headers[index];
        if (!header.IsEmpty() && header.Contains(x, y))
        {
            return static_cast<int>(index);
        }
    }
    return -1;
}

} // namespace ui
