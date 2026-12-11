#pragma once

#include "ui/Widgets.h"

// 应用自己的控件 id 分配表。
//
// 框架只拥有它自己绘制与命中的那几个按钮（标题栏的菜单按钮与窗口三键，
// 见 ui/Widgets.h）；其余控件的身份、分段与容量都是本应用的知识，放在这里。
// 新增功能区＝在下面追加一段并补一条 static_assert，框架层不必知道。

namespace app
{
namespace widget
{

// 工具列按钮：与 Tools.h 的 kTools 表按下标一一对应。
constexpr ui::WidgetId kToolBase = 200;
constexpr ui::WidgetId kToolSlots = 32;

// 属性面板的滑杆行、网格开关与混合模式下拉。
constexpr ui::WidgetId kSliderBase = 300;
constexpr ui::WidgetId kSliderSlots = 16;
constexpr ui::WidgetId kCheckGrid = 316;
constexpr ui::WidgetId kComboBlend = 317;

// 图层面板：滚动条、增删/建组按钮与“新建矢量图层”。
constexpr ui::WidgetId kLayerBase = 400;
constexpr ui::WidgetId kLayerSlots = 16;
constexpr ui::WidgetId kLayerScroll = kLayerBase + 0;
constexpr ui::WidgetId kLayerAdd = kLayerBase + 1;
constexpr ui::WidgetId kLayerRemove = kLayerBase + 2;
constexpr ui::WidgetId kLayerGroup = kLayerBase + 3;
constexpr ui::WidgetId kLayerNewVector = kLayerBase + 4;
constexpr ui::WidgetId kLayerClipMask = kLayerBase + 5;

// 属性面板：滚动条、笔刷/图层/渐变分节与不透明度、径向渐变。
constexpr ui::WidgetId kPropertiesBase = 420;
constexpr ui::WidgetId kPropertiesSlots = 16;
constexpr ui::WidgetId kPropertiesScroll = kPropertiesBase + 0;
constexpr ui::WidgetId kSectionBrush = kPropertiesBase + 1;
constexpr ui::WidgetId kSectionLayer = kPropertiesBase + 2;
constexpr ui::WidgetId kSliderLayerOpacity = kPropertiesBase + 3;
constexpr ui::WidgetId kSectionGradient = kPropertiesBase + 4;
constexpr ui::WidgetId kCheckGradientRadial = kPropertiesBase + 5;

// 历史面板：滚动条与标题栏的撤销/重做按钮。
constexpr ui::WidgetId kHistoryBase = 440;
constexpr ui::WidgetId kHistorySlots = 8;
constexpr ui::WidgetId kHistoryScroll = kHistoryBase + 0;
constexpr ui::WidgetId kHistoryUndo = kHistoryBase + 1;
constexpr ui::WidgetId kHistoryRedo = kHistoryBase + 2;

// 色板：分节标题、“加入当前色”格子与各色块格子。
constexpr ui::WidgetId kSectionPalette = 480;
constexpr ui::WidgetId kPaletteAdd = 481;
constexpr ui::WidgetId kPaletteBase = 496;
constexpr ui::WidgetId kPaletteSlots = 32;

// 颜色这一段由两个面板共用：工具栏上的双色块占前三格，颜色面板从第四格起。
constexpr ui::WidgetId kColorBase = 560;
constexpr ui::WidgetId kColorSlots = 16;
constexpr ui::WidgetId kColorSwatch = kColorBase + 0;
constexpr ui::WidgetId kColorSecondary = kColorBase + 1;
constexpr ui::WidgetId kColorSwap = kColorBase + 2;

// 颜色面板：视图开关、滚动条、四条颜色滑轨（色相/饱和度/明度/不透明度）与色轮。
// 色轮外环取色相，内嵌方框取饱和度与明度；方框的命中矩形整个落在外环包围盒里，
// 靠登记顺序让方框先被扫到。
constexpr ui::WidgetId kColorPanelBase = kColorBase + 3;
constexpr ui::WidgetId kColorPanelSlots = 10;
constexpr ui::WidgetId kColorViewWheel = kColorPanelBase + 0;
constexpr ui::WidgetId kColorViewHsv = kColorPanelBase + 1;
constexpr ui::WidgetId kColorViewPalette = kColorPanelBase + 2;
constexpr ui::WidgetId kColorScroll = kColorPanelBase + 3;
constexpr ui::WidgetId kColorBarBase = kColorPanelBase + 4;
constexpr ui::WidgetId kColorBarSlots = 4;
constexpr ui::WidgetId kColorWheelRing = kColorPanelBase + 8;
constexpr ui::WidgetId kColorWheelSquare = kColorPanelBase + 9;

// 停靠形态的导航器：内容区点击/拖动用于移动视图，标题栏按钮把它浮出为卡片。
constexpr ui::WidgetId kNavigatorBase = 600;
constexpr ui::WidgetId kNavigatorSlots = 8;
constexpr ui::WidgetId kNavigatorView = kNavigatorBase + 0;
constexpr ui::WidgetId kNavigatorFloat = kNavigatorBase + 1;

constexpr ui::WidgetId kToolbarBase = 640;
constexpr ui::WidgetId kToolbarSlots = 32;

// 文字工具属性：分节标题、字号滑块、字体/对齐循环行与粗体/斜体开关。
constexpr ui::WidgetId kTextBase = 700;
constexpr ui::WidgetId kTextSlots = 16;
constexpr ui::WidgetId kSectionText = kTextBase + 0;
constexpr ui::WidgetId kSliderTextSize = kTextBase + 1;
constexpr ui::WidgetId kTextFontRow = kTextBase + 2;
constexpr ui::WidgetId kTextAlignRow = kTextBase + 3;
constexpr ui::WidgetId kCheckTextBold = kTextBase + 4;
constexpr ui::WidgetId kCheckTextItalic = kTextBase + 5;

// 形状编辑属性：选中矢量形状后的描边粗细、曲线平滑度、圆角、挤出厚度与颜色。
constexpr ui::WidgetId kShapeBase = 720;
constexpr ui::WidgetId kShapeSlots = 16;
constexpr ui::WidgetId kSectionShape = kShapeBase + 0;
constexpr ui::WidgetId kSliderShapeSize = kShapeBase + 1;
constexpr ui::WidgetId kShapeColorRow = kShapeBase + 2;
constexpr ui::WidgetId kSliderShapeSmooth = kShapeBase + 3;
constexpr ui::WidgetId kSliderCurveSmooth = kShapeBase + 4;
constexpr ui::WidgetId kSliderShapeCorner = kShapeBase + 5;
constexpr ui::WidgetId kSliderShapeThickness = kShapeBase + 6;

// 状态栏：图像处理进度与取消按钮。
constexpr ui::WidgetId kStatusBase = 740;
constexpr ui::WidgetId kStatusSlots = 8;
constexpr ui::WidgetId kProcessingCancel = kStatusBase + 0;

// 文档标签与关闭按钮：每个打开文档占两个稳定 id，数量上限由槽位约束。
constexpr ui::WidgetId kDocumentBase = 760;
constexpr ui::WidgetId kDocumentSlots = 64;
constexpr ui::WidgetId kDocumentTabBase = kDocumentBase;
constexpr ui::WidgetId kDocumentCloseBase = kDocumentBase + kDocumentSlots;
constexpr ui::WidgetId kInlineRename = 900;

// ---- 分段契约 ----
// 区段内部只追加不挪动；段与段之间不得重叠；整段必须落在框架保留区之外，
// 并在 ListView 行 id 区的下面。
static_assert(kToolBase + kToolSlots <= kSliderBase, "tool 与 slider 的 id 区重叠");
static_assert(kSliderBase + kSliderSlots <= kCheckGrid, "slider 与 check-grid 的 id 区重叠");
static_assert(kCheckGrid < kComboBlend, "check-grid 与 combo 的 id 重叠");
static_assert(kComboBlend < kLayerBase, "combo 与 layer 的 id 区重叠");
static_assert(kLayerBase + kLayerSlots <= kPropertiesBase, "layer 与 properties 的 id 区重叠");
static_assert(kPropertiesBase + kPropertiesSlots <= kHistoryBase, "properties 与 history 的 id 区重叠");
static_assert(kHistoryBase + kHistorySlots <= kSectionPalette, "history 与 palette 的 id 区重叠");
static_assert(kSectionPalette < kPaletteAdd && kPaletteAdd < kPaletteBase,
              "palette 头部与色块 id 的顺序错误");
static_assert(kPaletteBase + kPaletteSlots <= kColorBase, "palette 与 color 的 id 区重叠");
static_assert(kColorPanelBase + kColorPanelSlots <= kColorBase + kColorSlots,
              "颜色面板超出了 color 段的预留格数");
static_assert(kColorBase + kColorSlots <= kNavigatorBase, "color 与 navigator 的 id 区重叠");
static_assert(kNavigatorBase + kNavigatorSlots <= kToolbarBase, "navigator 与 toolbar 的 id 区重叠");
static_assert(kToolbarBase + kToolbarSlots <= kTextBase, "toolbar 与 text 的 id 区重叠");
static_assert(kTextBase + kTextSlots <= kShapeBase, "text 与 shape 的 id 区重叠");
static_assert(kShapeBase + kShapeSlots <= kStatusBase, "shape 与 status 的 id 区重叠");
static_assert(kStatusBase + kStatusSlots <= kDocumentBase, "status 与 document 的 id 区重叠");
static_assert(kDocumentCloseBase + kDocumentSlots <= kInlineRename,
              "document 的 id 区与行内编辑区重叠");
static_assert(kInlineRename < 0x00010000,
              "行内编辑 id 与 ListView 行 id 区重叠");
// 与应用段的上界无关：框架那两个按钮段落在 kToolBase 之前与 0x0000F000 之后，
// 这里只钉住"应用段不许越进框架的保留段"。
static_assert(kToolBase > ui::kMenuButtonBase + ui::kMenuButtonSlots,
              "应用段与框架的菜单按钮区重叠");
static_assert(kDocumentCloseBase + kDocumentSlots <= ui::kWindowButtonBase,
              "应用段与框架的窗口按钮区重叠");

} // namespace widget
} // namespace app
