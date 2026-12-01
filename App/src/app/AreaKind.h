#pragma once

#include "ui/Area.h"
#include "ui/AreaKey.h"
#include "ui/LayoutTree.h"

#include <string>
#include <string_view>
#include <vector>

// StarLightGlaze 的区域清单与布局策略。
//
// 框架（ui::Area / ui::LayoutTree）只认识"键"与"样式"；哪一个键是属性面板、
// 它默认多宽、能不能被拖走、存盘时叫什么名字，全部在这里。
namespace app
{
namespace area
{

// 区域身份。0 留给"没有身份"（根容器与普通分割容器）。
constexpr ui::AreaKey kRoot = ui::kNoAreaKey;
constexpr ui::AreaKey kHeader = 1;
constexpr ui::AreaKey kToolbar = 2;
constexpr ui::AreaKey kToolPanel = 3;
constexpr ui::AreaKey kCanvas = 4;
constexpr ui::AreaKey kSide = 5;
constexpr ui::AreaKey kProperties = 6;
constexpr ui::AreaKey kNavigator = 7;
constexpr ui::AreaKey kHistory = 8;
constexpr ui::AreaKey kColor = 9;
constexpr ui::AreaKey kStatusBar = 10;
constexpr ui::AreaKey kSidePanel = 11;

// 全部区域，按默认布局里的出现顺序；界面上需要"遍历所有区域"的地方都用它。
inline constexpr ui::AreaKey kAll[] = {
    kHeader, kToolbar, kToolPanel, kCanvas, kColor, kProperties, kNavigator, kHistory, kSidePanel,
    kStatusBar,
};

// 身份 → 绘制样式。框架只认样式。
ui::AreaStyle StyleOf(ui::AreaKey key);
// 可以被拖动、关闭、重新插入的面板（主视图与标题栏、工具栏、状态栏固定不动）。
bool IsPanel(ui::AreaKey key);
// 能铺满主体的区域才允许最大化；工具列/状态栏这类窄条不参与。
bool CanMaximize(ui::AreaKey key);
// 默认最小 / 固定 / 最大尺寸（DIP）。
float MinExtent(ui::AreaKey key);
float FixedExtent(ui::AreaKey key);
// 拖动时的尺寸上限，0 表示不限制（窄条形的工具列靠它防止被拉成一大块）。
float MaxExtent(ui::AreaKey key);
// 持久化用的文本记号与反解。
std::wstring Token(ui::AreaKey key);
ui::AreaKey FromToken(std::wstring_view token);
// 序列化整张表：名字、反解、容器后缀（侧栏用 's'）与必需区域。
ui::AreaTokens Tokens();
// 菜单、状态栏与拖动标签共用的区名。
std::wstring Name(ui::AreaKey key);

// 默认布局：标题栏 / 工具栏 / [工具列 | 颜色 | 画布 | 侧栏] / 状态栏。
ui::LayoutNode DefaultLayout(float sideWidth = 288.0f, float propertiesHeight = 380.0f,
                             float toolColumnWidth = 56.0f);
// 把面板插回默认位置：工具列与颜色列回主体，其余回侧栏（侧栏不存在时新建）。
bool InsertDefault(ui::LayoutNode& root, ui::AreaKey key);
// 序列化文本不含最小/最大尺寸，解析后用它把策略补回树上。
void ApplyExtents(ui::LayoutNode& root);

} // namespace area
} // namespace app
