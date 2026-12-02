#pragma once

#include "app/Command.h"
#include "app/EditorState.h"
#include "ui/LayoutHost.h"

namespace core
{
class Config;
}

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

    // 布局与窗口几何的配置映射。凡是「一个字段对应一个键」的标量设置都不在这里，
    // 它们在 AppSettings 里登记成 core::Settings 的绑定，读写自动往返；这里只剩下
    // 三件不适合绑定的事：布局树本身、旧配置的键迁移、窗口几何。
    // 不碰磁盘：文件的加载与落盘统一由 core::Settings 负责。
    class WorkspaceIO final
    {
    public:
        // 把布局树与窗口几何从配置里读回模型，并迁移旧版本遗留的键；
        // 返回 false 表示没有可用的配置（文件缺失或为空），调用方保持默认。
        // 绑定项（工具参数、面板开关、主题等）在调用本函数之前已由 Settings::Load 应用。
        static bool Restore(const core::Config& config, ui::LayoutHost& layout, EditorState& state,
                            CommandRegistry& commands, bool navigatorDocked,
                            WorkspaceWindowState& window);

        // root 非空时按画布上的实际几何回写布局尺寸。只写内存里的配置对象，
        // 落盘由调用方在同一次 Settings::Save 里完成。
        static void Store(core::Config& config, const ui::LayoutHost& layout,
                          const ui::Area* root, const CommandRegistry& commands,
                          const WorkspaceWindowState& window);
    };

} // namespace app
