#include "app/Application.h"

#include "ui/ListPanel.h"
#include "core/Log.h"
#include "ui/Area.h"
#include "ui/LayoutMetrics.h"

namespace app
{

// 面板域：装饰层。分割条、停靠与滚动会话都归 ui::LayoutHost。
void Application::DrawChromeOverlay()
{
    if (m_appUi.root == nullptr)
    {
        return;
    }

    m_appUi.documentTabs.Draw({ m_uiHost.Renderer(), m_uiHost.Text(), m_uiHost.ThemeRef(), *m_uiHost.Widgets().State(), m_uiHost.DpiScale() });
    if (const ui::Area* layers = m_appUi.root->FindKey(area::kSidePanel))
    {
        const ui::ListMetrics list =
            m_appUi.layersPanel->Metrics(layers->Bounds(), m_uiHost.DpiScale(), m_uiHost.ThemeRef());
        m_appUi.layersPanel->List().DrawDropIndicator(m_uiHost.Renderer(), m_uiHost.ThemeRef(), list,
                                                m_appUi.layersPanel->Scroll().Offset(), m_uiHost.DpiScale());
    }
    m_appUi.layoutCtrl.SplitterSession().Draw(m_uiHost.Renderer(), m_uiHost.ThemeRef(), m_uiHost.DpiScale());
}

} // namespace app
