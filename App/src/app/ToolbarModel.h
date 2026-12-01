#pragma once

#include "ui/Toolbar.h"

#include <functional>
#include <string>
#include <vector>

namespace app
{

    // 工具栏的随状态变化的输入：撤销/重做可用性、网格开关，以及快捷键文案查询。
    struct ToolbarState
    {
        bool canUndo = false;
        bool canRedo = false;
        bool showGrid = false;
        // 命令 → 快捷键文本；返回空串表示没有绑定。
        std::function<std::wstring(int command)> shortcut;
    };

    // 工具栏条目的静态排布与提示文本；命令分派仍由宿主完成。
    std::vector<ui::ToolbarItem> BuildToolbarItems(const ToolbarState& state);

} // namespace app
