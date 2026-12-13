#pragma once

#include "ui/ColorPanel.h"
#include "ui/ListPanel.h"
#include "app/NavigatorPanel.h"
#include "ui/PropertiesPanel.h"
#include "gfx/Types.h"
#include "ui/Area.h"
#include "app/ColorChipPanel.h"
#include "ui/IconListPanel.h"
#include "ui/ListView.h"
#include "app/StatusBarPanel.h"
#include "ui/Theme.h"
#include "ui/Glyphs.h"
#include "ui/Toolbar.h"
#include "ui/Widgets.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace gfx
{
class IRenderer;
class UiRenderer;
}

namespace app
{

    // 挂进布局区域的面板集合。装配只读取指针，不持有所有权。
    struct PanelSet
    {
        std::shared_ptr<ColorChipPanel> colorChip;
        std::shared_ptr<ui::IconListPanel> tool;
        std::shared_ptr<ui::PropertiesPanel> properties;
        std::shared_ptr<ui::ListPanel> layers;
        std::shared_ptr<NavigatorPanel> navigator;
        std::shared_ptr<ui::ColorPanel> color;
        std::shared_ptr<ui::ListPanel> history;
        std::shared_ptr<StatusBarPanel> statusBar;
    };

    // 每次重建布局前由宿主备好的面板内容：标题、菜单、工具栏项、状态文本与行模型。
    // 装配层只负责把这份内容分发给对应面板，不查询文档、历史或命令状态。
    struct PanelWidget
    {
        std::wstring windowTitle;
        std::vector<std::wstring> menuTitles;
        std::vector<ui::ToolbarItem> toolbarItems;
        std::wstring statusText;
        std::vector<ui::ListRow> layerRows;
        std::vector<ui::ListRow> historyRows;
        ui::ColorViews colorViews;
        bool canUndo = false;
        bool canRedo = false;
    };

    // 面板回调：面板只发出事件，落值、重贴浮层与绘制缩略图仍由宿主实现。
    // 宿主必须让这份表活过面板本身——面板只保存指针与函数入口。
    struct PanelCallbacks
    {
        std::function<void()> scrolled;
        std::function<void(ui::WidgetId id)> sliderBegin;
        std::function<void(ui::WidgetId id, float position)> sliderEdit;
        std::function<void(ui::WidgetId id, bool cancelled)> sliderEnd;
        std::function<void(float hue, float saturation, float value, float alpha)> colorEdited;
        std::function<void(gfx::IRenderer& renderer, const gfx::Rect& content, float scale)>
            paintNavigator;
        std::vector<std::wstring> toolTitles;
        // 工具按钮的图形，按 kTools 表序，与 toolTitles 一一对应。
        std::vector<ui::Glyph> toolIcons;
    };

    // 面板装配：按区域类型把面板、标题与内容模型挂上去。
    // 只依赖 ui::Area 与面板集合，不依赖 Application、文档或命令实现；
    // 面板创建与内容计算仍由宿主完成。
    class PanelAssembly final
    {
    public:
        // 一次性接上静态文案与交互回调；回调表必须由宿主长期持有。
        static void Wire(const PanelSet& panels, PanelCallbacks* callbacks);

        static void ConfigureArea(ui::Area& area, const PanelSet& panels,
                                  const PanelWidget& content, const ui::Theme& theme);
    };

} // namespace app
