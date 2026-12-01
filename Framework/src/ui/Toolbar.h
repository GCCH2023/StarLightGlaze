#pragma once

#include "ui/Widgets.h"

#include <string>

namespace ui
{

enum class ToolbarIcon
{
    New,
    Open,
    Save,
    Undo,
    Redo,
    Grid,
    ZoomIn,
    ZoomOut,
    FitView,
    ActualSize
};

// 工具栏条目：separator 只占位并画分隔线，其余按图标按钮绘制。
// command 由应用解释，控件本身不依赖命令枚举。
struct ToolbarItem
{
    WidgetId id = kNoWidget;
    ToolbarIcon icon = ToolbarIcon::New;
    std::wstring tooltip;
    int command = 0;
    bool separator = false;
    bool enabled = true;
    bool toggled = false;
};

} // namespace ui
