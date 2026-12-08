#include "app/Application.h"

#include "core/Log.h"

#include <algorithm>

namespace app
{

// 视图开关域：只改与"看"有关的偏好（网格、主题、画布跟随面板），
// 不涉及文档内容，也不进撤销栈。
// 面板几何与分割条在 ApplicationPanels.cpp，提示气泡在 ApplicationTooltip.cpp，
// 指针拖拽的生命周期在 ApplicationPointer.cpp，滑杆落值在 ApplicationProperties.cpp。
void Application::ToggleGrid()
{
    m_state.showGrid = !m_state.showGrid;
    SLG_LOG_INFO("grid {}", m_state.showGrid ? "on" : "off");
    BuildLayout();
    Invalidate();
}

void Application::TogglePixelGrid()
{
    // 逐像素网格只影响绘制，不改布局；放大不足时由绘制处自行跳过。
    m_state.showPixelGrid = !m_state.showPixelGrid;
    SLG_LOG_INFO("pixel grid {}", m_state.showPixelGrid ? "on" : "off");
    Invalidate();
}

void Application::SetPixelGridThreshold(int screenPixels)
{
    // 阈值太小会让网格线糊成一片，下限钳到 2 屏幕像素。
    m_state.pixelGridThreshold = std::max(2, screenPixels);
    SLG_LOG_INFO("pixel grid threshold: {} px", m_state.pixelGridThreshold);
    Invalidate();
}

void Application::SetTheme(ui::ThemeKind kind, bool persist)
{
    // 主题只换颜色：两套主题的字体、字号、字重完全一致，文字测量结果不变，
    // 因此不需要重建布局，重画一帧即可。
    if (m_uiHost.ThemeRef().kind != kind || m_appUi.themeKind != kind)
    {
        m_appUi.themeKind = kind;
        m_uiHost.ThemeRef() = kind == ui::ThemeKind::Light ? ui::MakeLightTheme() : ui::MakeDarkTheme();
        SLG_LOG_INFO("theme {}", kind == ui::ThemeKind::Light ? "light" : "dark");
        if (persist)
        {
            SaveWorkspace();
        }
    }
    Invalidate();
}

void Application::ToggleCanvasFollowPanel()
{
    m_canvasFollowPanel = !m_canvasFollowPanel;
    SLG_LOG_INFO("canvas follow panel {}", m_canvasFollowPanel ? "on" : "off");
    SaveWorkspace();
    Invalidate();
}

} // namespace app
