#pragma once

#include "ui/Menu.h"
#include "ui/Widget.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace gfx
{
class IRenderer;
class ITextRenderer;
class TextRenderer;
class UiRenderer;
} // namespace gfx

namespace ui
{
struct Theme;
struct UiState;
class MenuBar;

// 菜单栏控件：拥有菜单栏与下拉/子菜单的全部交互状态——当前打开的菜单、悬停项、
// 按下项、子菜单展开与跟随、Alt/F10 焦点循环、助记字母与键盘导航。
//
// 宿主只提供三件事：条目从哪来（按打开下标构建）、命令怎么执行、菜单栏按钮的
// 锚点在哪；外加两个通知：需要重绘/同步焦点、窗口边界查询。
// 打开/关闭/切换/点外部收起/横向跟随全部由控件自己判断，宿主把指针与按键原样
// 交进来即可，不需要知道菜单此刻是开着还是关着。
// 右键菜单由 ui::ContextMenu 承载，两者互不影响。
class MenuBar final : public Widget
{
public:
    using EntriesFn = std::function<std::vector<MenuEntry>()>;
    using ExecuteFn = std::function<void(int command, const std::wstring& tag)>;
    using AnchorFn = std::function<bool(int index, gfx::Rect* out)>;
    using WindowBoundsFn = std::function<gfx::Rect()>;
    using NotifyFn = std::function<void()>;
    // 菜单需要独占鼠标（按下条目后跟到抬起）时，由宿主完成真正的捕获调用。
    using CaptureFn = std::function<void(bool)>;

    // 指针下沉的结果：非 Ignore 就是"这次输入已经处理完"，宿主不要再往下传。
    enum class InputResult
    {
        Ignore,   // 与菜单无关，宿主按原逻辑处理
        Consumed, // 已处理
    };

    void Configure(EntriesFn entries, ExecuteFn execute, AnchorFn anchor,
                   WindowBoundsFn windowBounds, NotifyFn notify, int menuCount);
    // 捕获原语：菜单自己决定何时申请与归还，宿主只提供这一句平台调用。
    void SetCaptureGate(CaptureFn gate);
    // 菜单栏按钮被哪个菜单占着，是绘制层要读的状态：菜单是它的唯一写者，
    // 宿主不必再把打开下标抄进自己的交互状态里。
    void BindState(UiState* state);
    // 视觉资源由宿主提供：字号缩放、主题与文本渲染器都随 DPI/主题变化。
    void SetVisuals(gfx::ITextRenderer* text, const Theme* theme, float scale);
    // 客户区或 DPI 变化后重算弹层几何：菜单栏按新按钮矩形取样，
    // 右键菜单沿用触发点，由 Layout 钳进新客户区；子菜单跟随父条目。
    void Relayout(const gfx::Rect& windowBounds);

    // ---- 输入 ----
    // 点：按钮命中就开/关/切换，展开时点别处收起。全部判断在这里。
    InputResult PointerDown(float x, float y);
    // 移动：条目/子菜单高亮，展开期间横向跟随到相邻菜单。
    InputResult PointerMove(float x, float y);
    // 抬起：按下与抬起落在同一条目上才执行命令。
    InputResult PointerUp(float x, float y);
    // 指针离开窗口：清条目高亮，收起子菜单，不动已打开的菜单。
    void PointerLeave();
    // 菜单栏按钮命中：返回下标，-1 表示不在任何按钮上。
    int BarIndexAt(float x, float y) const;
    // 指针是否落在可点击的条目上（条目与已展开的子菜单）：宿主用它决定手型光标。
    bool PointerOverEntry(float x, float y) const;

    // ---- 打开/关闭 ----
    // 菜单栏按钮：index 越界或锚点找不到时返回 false，不改动当前状态。
    bool OpenBar(int index);
    void Close();
    void OpenSubmenu(int parentItem);
    void OpenSubmenuIfAny(int parentItem);
    void CloseSubmenu();

    // ---- 查询 ----
    bool IsOpen() const noexcept { return m_popup.IsOpen(); }
    bool HasSubmenu() const noexcept { return m_submenuParent >= 0; }
    int OpenIndex() const noexcept { return m_openIndex; }
    const MenuPopup& Popup() const noexcept { return m_popup; }
    const MenuPopup& SubmenuPopup() const noexcept { return m_submenu; }
    const std::vector<MenuEntry>& Entries() const noexcept { return m_popup.Entries(); }
    const std::vector<MenuEntry>& SubEntries() const noexcept { return m_submenu.Entries(); }
    int HoverItem() const noexcept { return m_hoverItem; }
    int PressedItem() const noexcept { return m_pressedItem; }
    int SubmenuParent() const noexcept { return m_submenuParent; }
    int SubHoverItem() const noexcept { return m_subHoverItem; }
    int SubPressedItem() const noexcept { return m_subPressedItem; }
    bool BarFocused() const noexcept { return m_barFocus; }
    int BarIndex() const noexcept { return m_barIndex; }
    bool HasPressed() const noexcept { return m_pressedItem >= 0 || m_subPressedItem >= 0; }

    // ---- 指针 ----
    // 条目/子菜单高亮与子菜单展开；菜单栏按钮的悬停切换由宿主负责（它才知道控件矩形）。
    void UpdateItemHover(float x, float y);
    // 指针离开窗口：只清主条目的高亮，不动已展开的子菜单；返回是否发生变化。
    bool ClearHover();
    bool HoverKeepsSubmenu(float x, float y) const;
    // 左键按下：命中主/子条目则记录按下项并展开悬停子菜单；返回是否消费。
    bool PressItem(float x, float y);
    // 左键抬起：与按下项一致时取出条目并返回 true，调用方负责关闭和执行。
    bool ReleaseItem(float x, float y, MenuEntry* outEntry);
    void ClearPress();

    // ---- 键盘 ----
    void MoveHover(int direction);
    void MoveSubHover(int direction);
    bool ActivateMnemonic(wchar_t letter);
    // Enter：子菜单打开时执行子项，否则展开子菜单或执行当前项。
    void ExecuteHovered();
    // 左右方向键：只对菜单栏来源生效，切到相邻菜单。
    void StepBar(int direction);
    // Alt/F10 焦点：index < 0 退出焦点；只改焦点，不开菜单。
    void FocusBar(int index);
    void StepBarFocus(int direction);
    // 菜单展开期间的键盘导航：方向键、回车、Tab、Esc 与助记字母。
    // 返回 true 表示按键已被菜单消费；F10 不认领，交给宿主处理焦点切换。
    bool HandleKey(unsigned key);

    void Draw(gfx::IRenderer& ui, gfx::ITextRenderer& text, const Theme& theme) const;

    // ---- Widget 统一事件签名：薄适配，状态机与上面的一致 ----
    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput& in) override;
    void OnPointerCancel() override;
    bool OnKey(const KeyInput& in) override;
    CursorKind CursorAt(float x, float y) const override;
    // 浮层光标路由用：nullopt 表示坐标不在本菜单弹层内；命中则返回该处光标。
    // 与 Widget::CursorAt 分开，因为后者没有“未命中”返回值。
    std::optional<CursorKind> PopupCursorAt(float x, float y) const;
    void Draw(const WidgetDrawContext& context) const override;

private:
    void ExecuteEntry(const MenuEntry& entry);
    void Notify();
    // 焦点态（未展开）下的按键：Alt/F10 进出焦点、左右换菜单、下/回车展开、Esc 退出。
    bool HandleFocusedKey(unsigned key);

    EntriesFn m_entries;
    ExecuteFn m_execute;
    AnchorFn m_anchor;
    WindowBoundsFn m_windowBounds;
    NotifyFn m_notify;
    CaptureFn m_capture;
    UiState* m_state = nullptr;
    int m_menuCount = 0;

    gfx::ITextRenderer* m_text = nullptr;
    const Theme* m_theme = nullptr;
    float m_scale = 1.0f;

    MenuPopup m_popup;
    MenuPopup m_submenu;
    int m_openIndex = -1;
    int m_hoverItem = -1;
    int m_pressedItem = -1;
    int m_submenuParent = -1;
    int m_subHoverItem = -1;
    int m_subPressedItem = -1;
    bool m_barFocus = false;
    int m_barIndex = 0;
};
} // namespace ui
