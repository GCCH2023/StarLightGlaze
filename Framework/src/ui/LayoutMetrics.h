#pragma once

#include "gfx/Types.h"

// 面板内部几何：布局、绘制与命中测试共用同一份计算，尺寸单位为 DIP。
namespace ui::layout
{

// 标题栏分两行：文档名与窗口按钮在上，整排菜单在下，两者不再争夺同一段横向空间。
constexpr float kHeaderTitleRow = 36.0f;
constexpr float kHeaderMenuRow = 30.0f;
constexpr float kHeaderHeight = kHeaderTitleRow + kHeaderMenuRow;
// 标题文字与右侧窗口按钮之间留出的最小间隙。
constexpr float kHeaderTitleGap = 10.0f;
constexpr float kMenuWidth = 62.0f;
constexpr float kMenuHeight = 26.0f;
constexpr float kMenuGap = 2.0f;
constexpr float kWindowButton = 46.0f;
constexpr float kToolButton = 40.0f;
constexpr float kToolGap = 6.0f;
constexpr float kToolbarHeight = 40.0f;
constexpr float kToolbarButton = 30.0f;
constexpr float kToolbarGap = 4.0f;
constexpr float kToolbarSeparator = 13.0f;
constexpr float kToolbarPadding = 10.0f;
constexpr float kSideTitle = 40.0f;
constexpr float kSidePadding = 10.0f;
constexpr float kListRow = 44.0f;
constexpr float kListRowGap = 6.0f;
constexpr float kTextFieldInset = 8.0f;
constexpr float kSectionHeader = 28.0f;
// 控件自身的尺寸：下拉与色块都按它绘制，行高由宿主决定。
constexpr float kComboHeight = 26.0f;
constexpr float kColorSwatchWidth = 56.0f;
constexpr float kColorSwatchHeight = 22.0f;
// 前景/背景双色块与交换按钮：从行尾向左依次排开，间隙固定。
constexpr float kColorPrimaryWidth = 44.0f;
constexpr float kColorSecondaryWidth = 34.0f;
constexpr float kColorSwapButton = 22.0f;
constexpr float kColorChipGap = 6.0f;

// 标题栏两行的分帧：布局、绘制、命中测试与自检共用同一份计算。
struct HeaderBands
{
    gfx::Rect titleRow;  // 第一行：文档名 + 窗口按钮
    gfx::Rect menuRow;   // 第二行：整排菜单
    gfx::Rect titleText; // 第一行内标题文字可用的矩形（已避开窗口按钮）
};

HeaderBands HeaderBandsFor(const gfx::Rect& bounds, float scale, float padding);

gfx::Rect SliderTrack(const gfx::Rect& row, float scale);
// 下拉控件在行内的矩形。
gfx::Rect ComboControl(const gfx::Rect& row, float scale);
// 颜色行右端的色块。
gfx::Rect ColorSwatch(const gfx::Rect& row, float scale);
// 双色行：前景色块、背景色块与交换按钮，共用同一条垂直中心线。
gfx::Rect ColorPrimary(const gfx::Rect& row, float scale);
gfx::Rect ColorSecondary(const gfx::Rect& row, float scale);
gfx::Rect ColorSwap(const gfx::Rect& row, float scale);
// 复选框在行内的方块。
gfx::Rect CheckBox(const gfx::Rect& row, float scale);

} // namespace ui::layout
