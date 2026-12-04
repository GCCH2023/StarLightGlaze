#include "app/PanelAssembly.h"

#include "app/AppMetrics.h"
#include "app/AreaKind.h"

namespace app
{

void PanelAssembly::Wire(const PanelSet& panels, PanelCallbacks* callbacks)
{
    if (callbacks == nullptr)
    {
        return;
    }
    panels.tool->SetTitles(callbacks->toolTitles);
    panels.tool->SetIcons(callbacks->toolIcons);
    // 属性面板滚动后锚点会移动，已展开的下拉/取色器要由宿主重贴；
    // 事件经面板回调回来，宿主不再按面板枚举特判。
    panels.properties->SetScrollCallback(
        [](void* context) { static_cast<PanelCallbacks*>(context)->scrolled(); }, callbacks);
    // 属性面板自己处理滑杆拖动：命中与 [0,1] 换算在面板里，宿主只落值。
    panels.properties->SetSliderCallbacks(
        { [](void* context, ui::WidgetId id)
          { static_cast<PanelCallbacks*>(context)->sliderBegin(id); },
          [](void* context, ui::WidgetId id, float position)
          { static_cast<PanelCallbacks*>(context)->sliderEdit(id, position); },
          [](void* context, ui::WidgetId id, bool cancelled)
          { static_cast<PanelCallbacks*>(context)->sliderEnd(id, cancelled); },
          callbacks });
    // 颜色面板自己处理色轮与滑轨拖动，结果经回调写回宿主状态。
    panels.color->SetEditCallback(
        [](void* context, float hue, float saturation, float value, float alpha)
        {
            static_cast<PanelCallbacks*>(context)->colorEdited(hue, saturation, value, alpha);
        },
        callbacks);
    panels.layers->SetEmptyHint(app::kEmptyLayerHint);
    panels.history->SetEmptyHint(app::kEmptyHistoryHint);
    // 停靠形态的导航器只提供外壳，缩略图仍由应用按当前视图绘制。
    panels.navigator->SetPainter(
        [callbacks](gfx::UiRenderer& renderer, const gfx::Rect& content, float scale)
        { callbacks->paintNavigator(renderer, content, scale); });
}

void PanelAssembly::ConfigureArea(ui::Area& area, const PanelSet& panels,
                                  const PanelWidget& content, const ui::Theme& theme)
{
    switch (area.Key())
    {
    case area::kHeader:
        area.SetTitle(content.windowTitle);
        area.SetMenuTitles(content.menuTitles);
        break;
    case area::kToolbar:
        area.SetToolbarItems(content.toolbarItems);
        area.SetPanel(panels.colorChip);
        break;
    case area::kToolPanel:
        area.SetTitle(app::kToolPanelTitle);
        area.SetPanel(panels.tool);
        break;
    case area::kProperties:
        area.SetTitle(app::kPropertiesTitle);
        // 面板只认「分节 + 行」，内容由宿主整体推送：
        // 哪些节、哪些行、叫什么、折叠到哪一步，都在 PanelWidget 里。
        area.SetPanel(panels.properties);
        break;
    case area::kSidePanel:
        area.SetTitle(app::kSidePanelTitle);
        panels.layers->SetTitlePadding(theme.padding);
        panels.layers->SetRows(content.layerRows);
        area.SetPanel(panels.layers);
        break;
    case area::kNavigator:
        area.SetTitle(L"导航器");
        area.SetPanel(panels.navigator);
        break;
    case area::kColor:
        area.SetTitle(L"颜色");
        panels.color->SetViews(content.colorViews);
        area.SetPanel(panels.color);
        break;
    case area::kHistory:
        area.SetTitle(app::kHistoryTitle);
        panels.history->SetTitlePadding(theme.padding);
        panels.history->SetEmptyHint(app::kEmptyHistoryHint);
        const auto slot = [](ui::WidgetId id) { return id - app::widget::kHistoryBase; };
        panels.history->SetTitleButtons({
            { slot(app::widget::kHistoryUndo), ui::ControlIcon::Undo, content.canUndo },
            { slot(app::widget::kHistoryRedo), ui::ControlIcon::Redo, content.canRedo },
        });
        panels.history->SetRows(content.historyRows);
        area.SetPanel(panels.history);
        break;
    case area::kStatusBar:
        area.SetTitle(content.statusText);
        area.SetPanel(panels.statusBar);
        break;
    default:
        break;
    }
}

} // namespace app
