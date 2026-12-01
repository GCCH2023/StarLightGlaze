#include "ui/FocusManager.h"

#include "ui/WidgetTree.h"

#include <algorithm>

namespace ui
{

bool FocusManager::Cycle(int direction) noexcept
{
    if (m_order.empty())
    {
        return false;
    }

    const int count = static_cast<int>(m_order.size());
    const int step = direction < 0 ? -1 : 1;
    const auto current = std::find(m_order.begin(), m_order.end(), m_widgets->Focused());
    int index = current != m_order.end()
                    ? static_cast<int>(current - m_order.begin())
                    : (step > 0 ? -1 : 0);
    index = (index + step + count) % count;
    m_widgets->SetFocused(m_order[static_cast<size_t>(index)]);
    return true;
}

} // namespace ui
