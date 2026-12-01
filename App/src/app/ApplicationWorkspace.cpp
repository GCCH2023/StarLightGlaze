#include "app/Application.h"

#include "app/WorkspaceIO.h"

namespace app
{

// 工作区读写域：只做"磁盘状态 ↔ 宿主成员"的搬运。
// 序列化格式与容错在 WorkspaceIO，导航器与主题这类子系统由宿主在这里同步。
void Application::LoadWorkspace()
{
    bool navigatorCollapsed = m_appUi.navigatorPanel->Collapsed();
    int navigatorCorner = m_appUi.navigatorPanel->Corner();
    WorkspaceWindowState window;
    if (!WorkspaceIO::Load(m_appUi.layoutCtrl, m_state, m_commands, m_canvasFollowPanel,
                           m_navigatorDocked, navigatorCollapsed, navigatorCorner, window,
                           m_appUi.themeKind))
    {
        return;
    }
    // 配置读回后由宿主把窗口与面板同步到读出的状态。
    m_appUi.navigatorPanel->SetCollapsed(navigatorCollapsed);
    m_appUi.navigatorPanel->SetCorner(navigatorCorner);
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
    WorkspaceIO::Save(m_appUi.layoutCtrl, m_appUi.root.get(), m_state, m_commands, m_canvasFollowPanel,
                      m_navigatorDocked, m_appUi.navigatorPanel->Collapsed(),
                      m_appUi.navigatorPanel->Corner(), window, m_appUi.themeKind);
}

} // namespace app
