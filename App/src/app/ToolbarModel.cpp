#include "app/ToolbarModel.h"

#include "app/Command.h"
#include "app/WidgetIds.h"
#include "ui/Widgets.h"

#include <format>
#include <utility>

namespace app
{

std::vector<ui::ToolbarItem> BuildToolbarItems(const ToolbarState& state)
{
    const auto tip = [&state](const wchar_t* name, Command command)
    {
        const std::wstring key =
            state.shortcut ? state.shortcut(static_cast<int>(command)) : std::wstring{};
        return key.empty() ? std::wstring(name) : std::format(L"{} ({})", name, key);
    };
    const auto item = [](int index, ui::ToolbarIcon icon, std::wstring tooltip,
                         Command command, bool enabled = true, bool toggled = false)
    {
        ui::ToolbarItem entry;
        entry.id = app::widget::kToolbarBase + static_cast<ui::WidgetId>(index);
        entry.icon = icon;
        entry.tooltip = std::move(tooltip);
        entry.command = static_cast<int>(command);
        entry.enabled = enabled;
        entry.toggled = toggled;
        return entry;
    };
    const auto separator = [](int index)
    {
        ui::ToolbarItem entry;
        entry.id = app::widget::kToolbarBase + static_cast<ui::WidgetId>(index);
        entry.separator = true;
        return entry;
    };

    return {
        item(0, ui::ToolbarIcon::New, tip(L"新建", Command::NewDocument),
             Command::NewDocument),
        item(1, ui::ToolbarIcon::Open, tip(L"打开", Command::OpenDocument),
             Command::OpenDocument),
        item(2, ui::ToolbarIcon::Save, tip(L"保存", Command::SaveDocument),
             Command::SaveDocument),
        separator(3),
        item(4, ui::ToolbarIcon::Undo, tip(L"撤销", Command::Undo), Command::Undo,
             state.canUndo),
        item(5, ui::ToolbarIcon::Redo, tip(L"重做", Command::Redo), Command::Redo,
             state.canRedo),
        separator(6),
        item(7, ui::ToolbarIcon::Grid, tip(L"显示网格", Command::ToggleGrid),
             Command::ToggleGrid, true, state.showGrid),
        separator(8),
        item(9, ui::ToolbarIcon::ZoomIn, tip(L"放大", Command::ZoomIn), Command::ZoomIn),
        item(10, ui::ToolbarIcon::ZoomOut, tip(L"缩小", Command::ZoomOut), Command::ZoomOut),
        item(11, ui::ToolbarIcon::FitView, tip(L"适应窗口", Command::FitView),
             Command::FitView),
        item(12, ui::ToolbarIcon::ActualSize, tip(L"实际大小", Command::ActualSize),
             Command::ActualSize),
    };
}

} // namespace app
