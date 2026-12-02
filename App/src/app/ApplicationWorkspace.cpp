#include "app/Application.h"

#include "app/AppSettings.h"
#include "app/WorkspaceIO.h"

namespace app
{

// 工作区读写域：只做"磁盘状态 ↔ 宿主成员"的搬运。
// 文件读写与「键 ↔ 字段」的绑定在 core::Settings（登记见 AppSettings）；
// 布局树、旧键迁移与窗口几何在 WorkspaceIO；主题的落地由宿主在这里调用。
void Application::LoadWorkspace()
{
    // 顺序有讲究：先登记绑定，再 Load —— Load 只把文件里的值应用到已有绑定上。
    // 没有这一步，工具参数、面板开关、颜色这些键读出来也没人接。
    RegisterEditorSettings(m_settings, m_state, m_appUi, m_canvasFollowPanel, m_navigatorDocked);
    if (!m_settings.Load(core::WorkspacePath()))
    {
        return;
    }

    WorkspaceWindowState window;
    if (!WorkspaceIO::Restore(m_settings.Raw(), m_appUi.layoutCtrl, m_state, m_commands,
                              m_navigatorDocked, window))
    {
        return;
    }
    // 布局树与窗口几何读回后，由宿主把它们同步到窗口。
    if (window.valid)
    {
        m_savedWindowRect = { static_cast<float>(window.left),
                              static_cast<float>(window.top),
                              static_cast<float>(window.left + window.width),
                              static_cast<float>(window.top + window.height) };
    }
    m_hasSavedGeometry = window.valid;
    m_startMaximized = window.maximized;
    SetTheme(m_appUi.themeKind, false);
}

void Application::SaveWorkspace() const
{
    // 窗口几何来自当前放置状态；窗口不可用时保持无效，配置里的旧值也不覆盖。
    WorkspaceWindowState window;
    const ui::WindowPlacement placement = m_windowHost->Placement();
    if (placement.valid)
    {
        const gfx::Rect& rect = placement.bounds;
        window = { true, static_cast<int>(rect.left), static_cast<int>(rect.top),
                   static_cast<int>(rect.Width()), static_cast<int>(rect.Height()),
                   placement.maximized };
    }
    WorkspaceIO::Store(m_settings.Raw(), m_appUi.layoutCtrl, m_appUi.root.get(), m_commands,
                       window);
    // 注册的设置项与工作区键写进同一份配置，最后统一落盘一次：
    // 既不会出现两处各写一半，也不会把对方刚写的键覆盖掉。
    m_settings.Save();
}

} // namespace app
