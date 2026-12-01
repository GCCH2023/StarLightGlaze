#include "ui/Selection.h"

#include <algorithm>
#include <utility>

namespace ui
{

namespace
{

int PositionOf(const std::vector<uint32_t>& order, uint32_t id)
{
    const auto found = std::find(order.begin(), order.end(), id);
    return found == order.end() ? -1 : static_cast<int>(found - order.begin());
}

} // namespace

bool SelectionModel::IsSelected(uint32_t id) const
{
    return id != 0 && std::find(m_ids.begin(), m_ids.end(), id) != m_ids.end();
}

void SelectionModel::Clear()
{
    m_ids.clear();
    m_anchor = 0;
    m_active = 0;
}

void SelectionModel::SetState(std::vector<uint32_t> ids, uint32_t anchor, uint32_t active)
{
    m_ids = std::move(ids);
    m_anchor = anchor;
    m_active = active;
}

void SelectionModel::Select(uint32_t id, Mode mode, const std::vector<uint32_t>& order)
{
    if (id == 0)
    {
        return;
    }

    switch (mode)
    {
    case Mode::Replace:
        m_ids.assign(1, id);
        m_anchor = id;
        m_active = id;
        break;
    case Mode::Toggle:
    {
        const auto found = std::find(m_ids.begin(), m_ids.end(), id);
        if (found != m_ids.end())
        {
            m_ids.erase(found);
            if (m_active == id)
            {
                m_active = m_ids.empty() ? 0 : m_ids.back();
            }
        }
        else
        {
            m_ids.push_back(id);
            m_active = id;
        }
        // 切选也算挪了起点，随后的 Shift 连选从这里算起。
        m_anchor = id;
        break;
    }
    case Mode::Range:
    {
        const int anchor = PositionOf(order, m_anchor);
        const int target = PositionOf(order, id);
        if (anchor < 0 || target < 0)
        {
            m_ids.assign(1, id);
            m_anchor = id;
        }
        else
        {
            const int from = std::min(anchor, target);
            const int to = std::max(anchor, target);
            m_ids.assign(order.begin() + from, order.begin() + to + 1);
        }
        m_active = id;
        break;
    }
    }
}

void SelectionModel::Prune(const std::vector<uint32_t>& order)
{
    m_ids.erase(std::remove_if(m_ids.begin(), m_ids.end(),
                               [&order](uint32_t id) { return PositionOf(order, id) < 0; }),
                m_ids.end());
    if (m_active != 0 && PositionOf(order, m_active) < 0)
    {
        m_active = m_ids.empty() ? 0 : m_ids.back();
    }
    if (m_anchor != 0 && PositionOf(order, m_anchor) < 0)
    {
        m_anchor = m_active;
    }
}

} // namespace ui
