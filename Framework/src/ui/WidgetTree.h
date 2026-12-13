#pragma once

#include "ui/Widget.h"
#include "ui/Widgets.h"

#include <vector>

namespace ui
{

// 控件交互状态 + 控件注册表。
// 注册表把命中得到的 id 还原成控件本体：框架只认 id，按下/移动/抬起由控件自己处理。
// 注册不转移所有权，控件必须活到注销或注册表销毁为止。
class WidgetTree
{
public:
    const UiState& State() const noexcept { return m_state; }
    UiState* State() noexcept { return &m_state; }

    WidgetId Hovered() const noexcept { return m_state.Hovered(); }
    WidgetId Pressed() const noexcept { return m_state.Pressed(); }
    WidgetId Focused() const noexcept { return m_state.Focused(); }
    int OpenMenu() const noexcept { return m_state.OpenMenu(); }
    bool WindowMaximized() const noexcept { return m_state.WindowMaximized(); }

    void SetHovered(WidgetId id) noexcept { m_state.SetHovered(id); }
    void SetPressed(WidgetId id) noexcept { m_state.SetPressed(id); }
    void SetFocused(WidgetId id) noexcept { m_state.SetFocused(id); }
    void SetOpenMenu(int index) noexcept { m_state.SetOpenMenu(index); }
    void SetWindowMaximized(bool maximized) noexcept { m_state.SetWindowMaximized(maximized); }
    void ClearTransient() noexcept { m_state.ClearTransient(); }

    // ---- 控件注册表 ----
    // 一个控件可以占一段 id（标签页这类按槽位编号的控件），闭区间 [firstId, lastId]。
    void RegisterWidget(Widget& widget, WidgetId firstId, WidgetId lastId) noexcept
    {
        m_registry.push_back({ &widget, firstId, lastId });
    }
    void RegisterWidget(Widget& widget, WidgetId id) noexcept { RegisterWidget(widget, id, id); }
    void UnregisterWidget(const Widget& widget) noexcept
    {
        for (auto it = m_registry.begin(); it != m_registry.end();)
        {
            it = it->widget == &widget ? m_registry.erase(it) : it + 1;
        }
    }
    // 按 id 找控件；区间重叠时后注册的优先——后注册的控件盖在上面。
    Widget* FindWidget(WidgetId id) const noexcept
    {
        if (id == kNoWidget)
        {
            return nullptr;
        }
        for (auto it = m_registry.rbegin(); it != m_registry.rend(); ++it)
        {
            if (id >= it->firstId && id <= it->lastId)
            {
                return it->widget;
            }
        }
        return nullptr;
    }

private:
    struct Registration
    {
        Widget* widget = nullptr;
        WidgetId firstId = kNoWidget;
        WidgetId lastId = kNoWidget;
    };

    UiState m_state;
    std::vector<Registration> m_registry;
};

} // namespace ui
