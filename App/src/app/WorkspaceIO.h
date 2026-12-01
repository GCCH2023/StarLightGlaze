#pragma once

#include "app/Command.h"
#include "app/EditorState.h"
#include "ui/LayoutHost.h"
#include "ui/Theme.h"

namespace ui
{
class Area;
}

namespace app
{

    // 旧版配置只有三个尺寸键，读取时把过小的值抬到可用的下限。
    inline constexpr float kWorkspaceMinSideWidth = 220.0f;
    inline constexpr float kWorkspaceMinPropertiesHeight = 200.0f;
    inline constexpr float kWorkspaceMinToolColumnWidth = 44.0f;

    // 窗口几何：保存时从 WINDOWPLACEMENT 摘出，加载时还原启动位置。
    struct WorkspaceWindowState
    {
        bool valid = false;
        int left = 0;
        int top = 0;
        int width = 0;
        int height = 0;
        bool maximized = false;
    };

    // 工作区持久化：布局树、分节折叠、工具参数、导航器形态、窗口几何与主题的
    // 配置文件读写。只碰模型对象与配置键，不依赖窗口、面板或 Application；
    // 几何重建、主题应用与面板同步仍由宿主完成。
    class WorkspaceIO final
    {
    public:
        // 从磁盘读回并迁移旧配置；返回 false 表示文件缺失或为空，调用方保持默认。
        static bool Load(ui::LayoutHost& layout, EditorState& state, CommandRegistry& commands,
                         bool& canvasFollowPanel, bool& navigatorDocked,
                         bool& navigatorCollapsed, int& navigatorCorner,
                         WorkspaceWindowState& window, ui::ThemeKind& theme);

        // root 非空时按画布上的实际几何回写布局尺寸；返回落盘是否成功。
        static bool Save(const ui::LayoutHost& layout, const ui::Area* root,
                         const EditorState& state, const CommandRegistry& commands,
                         bool canvasFollowPanel, bool navigatorDocked,
                         bool navigatorCollapsed, int navigatorCorner,
                         const WorkspaceWindowState& window, ui::ThemeKind theme);
    };

} // namespace app
