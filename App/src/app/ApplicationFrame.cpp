#include "app/Application.h"

namespace app
{

// 帧编排域：设备起止与帧所有权在 UiHost，这里只决定"画什么、按什么顺序"。
// 面板自身的数据推送与绘制在各自面板里，场景（画布）在外层先于面板绘制。
void Application::RenderFrame()
{
    m_uiHost.RenderFrame(m_windowHost->ClientBounds(), m_uiHost.ThemeRef().windowBackground,
                         [this] { ComposeFrame(); });
}

void Application::ComposeFrame()
{
    UpdateCanvasView();
    // 缩略图跟着像素走：内容变了的层重算，图层消失或变空的那张顺手回收。
    // 新建/回收才会让行里的指针失效，那时才重建行；单纯改内容不必动列表。
    if (RefreshLayerThumbnails() && m_appUi.layersPanel != nullptr)
    {
        m_appUi.layersPanel->SetRows(BuildLayerRows());
    }
    m_uiHost.Widgets().SetWindowMaximized(m_windowHost->Maximized());
    // 状态栏与滑块文本随缩放、工具、当前图层变化，每帧重算一次。
    UpdateRuntimeText();
    // 所有面板的数据在这里一次性推下去：面板只读自己的 model，不回读宿主状态。
    PushPanelModels();
    if (m_appUi.root != nullptr)
    {
        m_appUi.root->Draw(m_uiHost.Renderer(), m_uiHost.Text(), m_uiHost.ThemeRef(), *m_uiHost.Widgets().State());
    }
    DrawCanvasView();
    DrawChromeOverlay();
    DrawPanelDragOverlay();
    DrawTextEditOverlay();
    DrawPopups();
    DrawTooltip();
}

void Application::Invalidate()
{
    m_windowHost->Invalidate();
}

} // namespace app
