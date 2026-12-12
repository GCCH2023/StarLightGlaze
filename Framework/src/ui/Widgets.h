#pragma once

#include <cstdint>

namespace ui
{

using WidgetId = uint32_t;
constexpr WidgetId kNoWidget = 0;
// 画布内容不是控件，但要在同一套命中流程里占据"最底层"的槽位；
// 取值远离应用控件 id，避免与常规控件混淆。
constexpr WidgetId kCanvasWidget = 0xFFFFFFFEu;

// 指针悬停时的系统光标形态。与窗口平台解耦，控件只回答"这里该是什么光标"。
enum class CursorKind
{
    Arrow,
    Hand,
    Cross,
    IBeam,
    SizeAll,
    SizeWestEast,
    SizeNorthSouth,
    // 画笔类工具在画布上用的窄光标：系统箭头去掉箭柄、余下部分闭合成的箭头头部。
    // 比十字细得多，落笔时不会盖住笔尖附近一两个像素。
    Brush,
    // 取色光标：斜向滴管，尖端即热点。吸管工具、画布右键取色、
    // 色轮/取色器的饱和度-明度方框上都用它，提示"这里取的是颜色"。
    Eyedropper,
    // 计数哨兵，不是有效光标。
    Count,
};

// ---- 框架自有的控件 id ----
// 只有框架自己绘制、自己命中的按钮才配 id 常量：标题栏的菜单按钮与窗口三键。
// 菜单按钮的文字与个数由宿主给（Area::SetMenuTitles），但按钮本体是框架画的，
// 所以 id 也归框架，宿主只按 id 响应命令。
// 其余所有控件 id 都是应用知识，见 app/WidgetIds.h。
constexpr WidgetId kMenuButtonBase = 100;
constexpr WidgetId kMenuButtonSlots = 16;

// 窗口三键单独占一段，位置远离其他段：以后插入新的框架按钮不必重排。
constexpr WidgetId kWindowButtonBase = 0x0000F000;
constexpr WidgetId kWindowButtonSlots = 8;
constexpr WidgetId kWindowMinimize = kWindowButtonBase + 0;
constexpr WidgetId kWindowMaximize = kWindowButtonBase + 1;
constexpr WidgetId kWindowClose = kWindowButtonBase + 2;

static_assert(kMenuButtonBase + kMenuButtonSlots <= kWindowButtonBase,
              "菜单按钮段与窗口按钮段重叠");

// 窗口宿主拥有的通用交互状态。字段不公开，控件只读查询，框架通过 WidgetTree 更新。
struct UiState
{
    WidgetId Hovered() const noexcept { return hovered; }
    WidgetId Pressed() const noexcept { return pressed; }
    WidgetId Focused() const noexcept { return focused; }
    int OpenMenu() const noexcept { return openMenu; }
    bool WindowMaximized() const noexcept { return windowMaximized; }

    bool IsHovered(WidgetId id) const noexcept { return id != kNoWidget && hovered == id; }
    bool IsPressed(WidgetId id) const noexcept { return id != kNoWidget && pressed == id; }
    bool IsFocused(WidgetId id) const noexcept { return id != kNoWidget && focused == id; }

    void SetHovered(WidgetId id) noexcept { hovered = id; }
    void SetPressed(WidgetId id) noexcept { pressed = id; }
    void SetFocused(WidgetId id) noexcept { focused = id; }
    void SetOpenMenu(int index) noexcept { openMenu = index; }
    void SetWindowMaximized(bool maximized) noexcept { windowMaximized = maximized; }

    void ClearTransient() noexcept
    {
        hovered = kNoWidget;
        pressed = kNoWidget;
        focused = kNoWidget;
        openMenu = -1;
    }

private:
    friend class WidgetTree;
    friend class MenuBar;

    WidgetId hovered = kNoWidget;
    WidgetId pressed = kNoWidget;
    WidgetId focused = kNoWidget;
    int openMenu = -1;
    bool windowMaximized = false;
};

} // namespace ui
