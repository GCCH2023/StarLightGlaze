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

// 右键菜单控件：菜单栏之外的弹出菜单都由它承载——面板/图层/文档标签右键、
// 输入框右键、以及以后新增的任意点锚定菜单。
//
// 它拥有弹层与子菜单的全部交互状态：悬停项、按下项、子菜单展开与跟随、
// 键盘导航、重排与绘制。宿主只提供条目、命令出口与重绘通知。
// TextInput 模式用于输入框右键：非导航键会先收起菜单，再把按键交回编辑框。
class ContextMenu final : public Widget
{
public:
    enum class Mode
    {
        Menu,
        TextInput
    };

    enum class KeyResult
    {
        NotHandled,        // 控件没有认领，按键继续下发
        Handled,           // 已消费，宿主直接返回
        CloseAndPassThrough // 已收起菜单（输入框场景），按键继续下发
    };

    using ExecuteFn = std::function<void(int command, const std::wstring& tag)>;
    using WindowBoundsFn = std::function<gfx::Rect()>;
    using NotifyFn = std::function<void()>;

    void Configure(ExecuteFn execute, WindowBoundsFn windowBounds, NotifyFn notify);
    // 视觉资源由宿主提供：字号缩放、主题与文本渲染器都随 DPI/主题变化。
    void SetVisuals(gfx::ITextRenderer* text, const Theme* theme, float scale);

    // 以 (x, y) 为零尺寸锚点展开；minWidth 供输入框菜单保持与控件同宽。
    void Open(float x, float y, std::vector<MenuEntry> entries, float minWidth = 0.0f,
              Mode mode = Mode::Menu);
    void Close();
    // 客户区或 DPI 变化后按记住的锚点重算几何，子菜单跟随父条目。
    void Relayout(const gfx::Rect& windowBounds);

    bool IsOpen() const noexcept { return m_popup.IsOpen(); }
    Mode CurrentMode() const noexcept { return m_mode; }
    const MenuPopup& Popup() const noexcept { return m_popup; }
    const MenuPopup& SubmenuPopup() const noexcept { return m_submenu; }
    const std::vector<MenuEntry>& Entries() const noexcept { return m_popup.Entries(); }
    int HoverItem() const noexcept { return m_hoverItem; }
    int PressedItem() const noexcept { return m_pressedItem; }
    int SubmenuParent() const noexcept { return m_submenuParent; }
    int SubHoverItem() const noexcept { return m_subHoverItem; }
    int SubPressedItem() const noexcept { return m_subPressedItem; }
    bool HasSubmenu() const noexcept { return m_submenuParent >= 0; }
    bool HasPressed() const noexcept { return m_pressedItem >= 0 || m_subPressedItem >= 0; }

    // ---- 指针 ----
    void UpdateItemHover(float x, float y);
    // 指针离开窗口：只清主条目高亮，不动已展开的子菜单；返回是否发生变化。
    bool ClearHover();
    // 左键按下：命中主/子条目则记录按下项并展开悬停子菜单；返回是否消费。
    bool PressItem(float x, float y);
    // 左键抬起：与按下项一致时执行该条目的命令；返回是否消费。
    bool ReleaseItem(float x, float y);
    void ClearPress();

    // ---- 键盘 ----
    // 导航/回车/助记统一在这里处理；输入框模式下普通按键会收起菜单再交回宿主。
    KeyResult HandleKey(unsigned key);

    void Draw(gfx::IRenderer& ui, gfx::ITextRenderer& text, const Theme& theme) const;

    // ---- Widget 统一事件签名：薄适配，状态机与上面的一致 ----
    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput& in) override;
    void OnPointerCancel() override;
    bool OnKey(const KeyInput& in) override;
    CursorKind CursorAt(float x, float y) const override;
    // 浮层光标路由用：nullopt 表示坐标不在本右键菜单弹层内；命中则返回该处光标。
    std::optional<CursorKind> PopupCursorAt(float x, float y) const;
    void Draw(const WidgetDrawContext& context) const override;

private:
    void OpenSubmenu(int parentItem);
    void OpenSubmenuIfAny(int parentItem);
    void CloseSubmenu();
    bool HoverKeepsSubmenu(float x, float y) const;
    void MoveHover(int direction);
    void MoveSubHover(int direction);
    bool ActivateMnemonic(wchar_t letter);
    void ExecuteHovered();
    void ExecuteEntry(const MenuEntry& entry);
    void Notify();

    ExecuteFn m_execute;
    WindowBoundsFn m_windowBoundsFn;
    NotifyFn m_notify;

    gfx::ITextRenderer* m_text = nullptr;
    const Theme* m_theme = nullptr;
    float m_scale = 1.0f;

    MenuPopup m_popup;
    MenuPopup m_submenu;
    gfx::Rect m_anchor{};
    gfx::Rect m_windowBounds{};
    float m_minWidth = 0.0f;
    Mode m_mode = Mode::Menu;
    int m_hoverItem = -1;
    int m_pressedItem = -1;
    int m_submenuParent = -1;
    int m_subHoverItem = -1;
    int m_subPressedItem = -1;
};
} // namespace ui
