#pragma once

#include "app/AreaKind.h"
#include "app/DocumentDialogs.h"
#include "app/PanelAssembly.h"
#include "app/WidgetIds.h"
#include "paint/BitmapLayer.h"
#include "paint/TextRaster.h"
#include "ui/Area.h"
#include "ui/ColorPicker.h"
#include "ui/ComboBox.h"
#include "ui/CommandPalette.h"
#include "ui/ContextMenu.h"
#include "ui/Dialog.h"
#include "ui/DocumentTabs.h"
#include "ui/InlineTextEdit.h"
#include "ui/KeymapPanel.h"
#include "ui/LayoutHost.h"
#include "ui/MenuBar.h"
#include "ui/Panel.h"
#include "ui/PopupStack.h"
#include "ui/TextEdit.h"
#include "ui/TextField.h"
#include "ui/Theme.h"
#include "ui/Tooltip.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace app
{

// 应用侧界面定义与控件状态：Application 只保留业务编排、命令分派、文档与工具，
// 布局树、菜单/工具栏条目、面板集合、浮层与文本会话等界面对象集中放在这里。
// 这里只做状态归拢，交互规则仍由 Application 与 ui 框架各自负责。
struct AppUi
{
    // 面板交互回调表：面板只保存指针，因此必须活过面板本身，故先于面板声明。
    PanelCallbacks panelCallbacks;

    // 主题种类与界面条目：数量决定菜单按钮与工具栏槽位，语义由 Application 解释。
    ui::ThemeKind themeKind = ui::ThemeKind::Dark;
    std::vector<ui::ToolbarItem> toolbarItems;
    std::vector<std::wstring> menuTitles;

    // 菜单栏与下拉/子菜单的全部交互状态都在控件里。
    ui::MenuBar menu;
    // 混合模式下拉是属性面板那一行的视图控件。
    ui::ComboBox blendCombo;
    ui::ColorPicker colorPicker;
    // 取色器当前锚在哪个色块上；窗口重排时按它重新贴靠。
    ui::WidgetId colorPickAnchor = app::widget::kColorSwatch;
    // 指针处取色（C）：弹层锚在指针点上，没有对应控件，重排时用记住的点重贴。
    bool quickColorPick = false;
    float quickColorPickX = 0.0f;
    float quickColorPickY = 0.0f;
    ui::Dialog dialog;
    // 正在接管指针拖动的面板内容；会话与坐标换算由框架持有。
    ui::PanelInputSession panelInput;
    // 布局里挂面板的叶子，按树序排好：按下时只查这几项。
    std::vector<ui::Area*> panelAreas;
    // 新建文档表单：字段、单位换算、预设与摘要逻辑在状态对象里。
    NewDocumentForm newDoc;
    // 确认类对话框的用途与待执行操作。
    PendingDocumentRequest pending;
    // 图像/画布大小、背景色与滤镜对话框的表单状态。
    ImageSizeDialogState imageSize;
    CanvasSizeDialogState canvasSize;
    BackgroundColorDialogState background;
    FilterDialogState filter;
    // 统一设置对话框的表单状态。
    SettingsDialogState settings;
    // 右键菜单：面板/图层/文档标签/输入框共用，点锚定、不参与菜单栏焦点。
    ui::ContextMenu contextMenu;

    // 文本编辑会话与选区。
    ui::InlineTextEdit renameEdit;
    bool caretVisible = false;
    // 画布上的文字编辑会话：输入模型、目标图层与取消时恢复所需的原始状态。
    ui::TextField canvasTextField;
    int textEditLayer = -1;
    int textEditPreviousActive = 0;
    bool textEditIsNew = false;
    uint32_t textEditLayerId = 0;
    std::shared_ptr<paint::BitmapLayer> textEditBackup;
    std::shared_ptr<paint::TextLayerSettings> textEditOriginal;
    std::shared_ptr<paint::TextLayerSettings> textEditSettings;
    gfx::Rect textEditOriginalBounds{};
    gfx::Rect textEditPainted{};
    // 鼠标选区的会话状态（连击计数、Anchor 归属）都在 ui::TextSelection 里。
    ui::TextSelection textSelection;

    // 命令面板、快捷键面板与浮层协调器。
    ui::CommandPalette palette;
    ui::KeymapPanel keymap;
    ui::PopupStack popups;

    // 界面布局：布局树、最大化、停靠与滚动归框架，应用只提供策略回调。
    ui::LayoutHost layoutCtrl;
    // 区域右键菜单的目标区域：菜单弹出后鼠标会离开原处，必须当场记下。
    ui::AreaKey contextArea = area::kRoot;
    // 拖动开始时的缩放：拖动期间以它为上限，往回调时画面能恢复原样。
    float splitterZoomBase = 0.0f;

    ui::Tooltip tooltip;
    ui::DocumentTabs documentTabs;

    // 根控件树：每次重建布局后换新，框架只读它做命中。
    std::unique_ptr<ui::Area> root;
    // 面板的内容实现：常驻一份，每帧只更新内容与展开状态，避免重建。
    std::shared_ptr<ui::PropertiesPanel> propertiesPanel = std::make_shared<ui::PropertiesPanel>();
    std::shared_ptr<ui::ListPanel> layersPanel = std::make_shared<ui::ListPanel>();
    std::shared_ptr<NavigatorPanel> navigatorPanel = std::make_shared<NavigatorPanel>();
    std::shared_ptr<StatusBarPanel> statusBarPanel = std::make_shared<StatusBarPanel>();
    std::shared_ptr<ui::IconListPanel> toolPanel = std::make_shared<ui::IconListPanel>();
    std::shared_ptr<ui::ListPanel> historyPanel = std::make_shared<ui::ListPanel>();
    std::shared_ptr<ui::ColorPanel> colorPanel = std::make_shared<ui::ColorPanel>();
    // 工具栏右端的前景/背景色块与交换按钮。
    std::shared_ptr<ColorChipPanel> colorChipPanel = std::make_shared<ColorChipPanel>();
};

} // namespace app
