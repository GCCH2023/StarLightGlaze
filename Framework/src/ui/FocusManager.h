#pragma once

#include "ui/Widgets.h"

#include <utility>
#include <vector>

namespace ui
{

class WidgetTree;

class FocusManager final
{
public:
    explicit FocusManager(WidgetTree& widgets) noexcept : m_widgets(&widgets) {}

    void SetOrder(std::vector<WidgetId> order) { m_order = std::move(order); }
    const std::vector<WidgetId>& Order() const noexcept { return m_order; }

    bool Cycle(int direction) noexcept;

private:
    WidgetTree* m_widgets;
    std::vector<WidgetId> m_order;
};

} // namespace ui
