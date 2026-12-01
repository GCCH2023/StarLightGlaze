#pragma once

#include "ui/Widgets.h"

namespace ui
{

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

private:
    UiState m_state;
};

} // namespace ui
