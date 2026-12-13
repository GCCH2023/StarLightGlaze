#include "ui/MenuBar.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Key.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <utility>

namespace ui
{
namespace
{
wchar_t UpperKey(wchar_t ch)
{
    return ch >= L'a' && ch <= L'z' ? static_cast<wchar_t>(ch - L'a' + L'A') : ch;
}
} // namespace

void MenuBar::Configure(EntriesFn entries, ExecuteFn execute, AnchorFn anchor,
                        WindowBoundsFn windowBounds, NotifyFn notify, int menuCount)
{
    m_entries = std::move(entries);
    m_execute = std::move(execute);
    m_anchor = std::move(anchor);
    m_windowBounds = std::move(windowBounds);
    m_notify = std::move(notify);
    m_menuCount = menuCount;
}

void MenuBar::SetCaptureGate(CaptureFn gate)
{
    m_capture = std::move(gate);
}

void MenuBar::SetVisuals(gfx::ITextRenderer* text, const Theme* theme, float scale)
{
    m_text = text;
    m_theme = theme;
    m_scale = scale > 0.0f ? scale : 1.0f;
}

void MenuBar::BindState(UiState* state)
{
    m_state = state;
    Notify();
}


bool MenuBar::OpenBar(int index)
{
    if (!m_entries || m_menuCount <= 0 || index < 0 || index >= m_menuCount ||
        m_text == nullptr || m_theme == nullptr || !m_anchor || !m_windowBounds)
    {
        return false;
    }
    gfx::Rect anchor;
    if (!m_anchor(index, &anchor))
    {
        return false;
    }

    m_openIndex = index;
    m_barIndex = index;
    m_hoverItem = -1;
    m_pressedItem = -1;
    CloseSubmenu();
    m_popup.Layout(anchor, m_entries(), m_scale, *m_theme, *m_text, m_windowBounds());
    Notify();
    return true;
}

void MenuBar::Relayout(const gfx::Rect& windowBounds)
{
    if (!m_popup.IsOpen() || m_text == nullptr || m_theme == nullptr || !m_anchor ||
        m_openIndex < 0)
    {
        return;
    }

    gfx::Rect anchor;
    if (!m_anchor(m_openIndex, &anchor))
    {
        // 找不到菜单栏锚点就保留旧几何，不在这里强行收起。
        return;
    }

    std::vector<MenuEntry> entries = m_popup.Entries();
    m_popup.Layout(anchor, std::move(entries), m_scale, *m_theme, *m_text, windowBounds);

    // 子菜单锚在父条目上，父菜单一动就得跟着贴；条目消失则收起。
    if (m_submenu.IsOpen() && m_submenuParent >= 0)
    {
        gfx::Rect itemAnchor;
        if (m_popup.ItemBounds(m_submenuParent, &itemAnchor))
        {
            std::vector<MenuEntry> children = m_submenu.Entries();
            m_submenu.Layout(itemAnchor, std::move(children), m_scale, *m_theme, *m_text,
                             windowBounds, MenuAnchor::Right);
        }
        else
        {
            CloseSubmenu();
        }
    }
}

void MenuBar::Close()
{
    if (!m_popup.IsOpen() && m_openIndex < 0 && m_submenuParent < 0)
    {
        return;
    }
    // 菜单栏焦点不清：Esc 的第一下只收下拉层，第二下才退出焦点。
    m_openIndex = -1;
    m_hoverItem = -1;
    m_pressedItem = -1;
    CloseSubmenu();
    m_popup.Clear();
    Notify();
}

void MenuBar::OpenSubmenu(int parentItem)
{
    if (!m_popup.IsOpen() || m_text == nullptr || m_theme == nullptr || !m_windowBounds)
    {
        return;
    }
    const auto& entries = m_popup.Entries();
    if (parentItem < 0 || parentItem >= static_cast<int>(entries.size()))
    {
        return;
    }

    const MenuEntry& entry = entries[static_cast<size_t>(parentItem)];
    gfx::Rect anchor;
    if (!entry.enabled || !entry.HasSubmenu() || !m_popup.ItemBounds(parentItem, &anchor))
    {
        return;
    }

    m_submenu.Layout(anchor, entry.children, m_scale, *m_theme, *m_text, m_windowBounds(),
                     MenuAnchor::Right);
    m_submenuParent = parentItem;
    m_subHoverItem = -1;
    m_subPressedItem = -1;
    Notify();
}

void MenuBar::OpenSubmenuIfAny(int parentItem)
{
    const auto& entries = m_popup.Entries();
    if (parentItem >= 0 && parentItem < static_cast<int>(entries.size()) &&
        entries[static_cast<size_t>(parentItem)].enabled &&
        entries[static_cast<size_t>(parentItem)].HasSubmenu())
    {
        OpenSubmenu(parentItem);
    }
}

void MenuBar::CloseSubmenu()
{
    if (m_submenuParent < 0 && !m_submenu.IsOpen())
    {
        return;
    }
    m_submenuParent = -1;
    m_subHoverItem = -1;
    m_subPressedItem = -1;
    m_submenu.Clear();
}

bool MenuBar::HoverKeepsSubmenu(float x, float y) const
{
    // 子菜单贴在父条目的右边缘，而父条目矩形比弹层内缩了一圈水平留白，
    // 两者之间留下一道缝：指针横移经过时既不在父条目、也不在子菜单里。
    // 子菜单展开期间父弹层整体都算「还停在菜单里」，指针才能真正走过去。
    return m_submenu.Bounds().Contains(x, y) || m_popup.Bounds().Contains(x, y);
}

void MenuBar::UpdateItemHover(float x, float y)
{
    if (!m_popup.IsOpen())
    {
        return;
    }

    const int mainItem = m_popup.HitTestItem(x, y);
    if (m_submenuParent >= 0)
    {
        const int subItem = m_submenu.HitTestItem(x, y);
        if (subItem >= 0)
        {
            if (subItem != m_subHoverItem)
            {
                m_subHoverItem = subItem;
                Notify();
            }
        }
        else if (mainItem >= 0)
        {
            // 移回父条目时保持展开，移到其他条目则切换子菜单。
            if (mainItem != m_submenuParent)
            {
                CloseSubmenu();
                m_hoverItem = mainItem;
                OpenSubmenuIfAny(mainItem);
                Notify();
            }
            else if (m_subHoverItem != -1)
            {
                // 指针回到父条目：子菜单那一行不该继续高亮。
                m_subHoverItem = -1;
                Notify();
            }
        }
        else if (!HoverKeepsSubmenu(x, y))
        {
            CloseSubmenu();
            if (m_hoverItem != -1)
            {
                m_hoverItem = -1;
            }
            Notify();
        }
        return;
    }

    if (mainItem != m_hoverItem)
    {
        m_hoverItem = mainItem;
        Notify();
    }
    OpenSubmenuIfAny(mainItem);
}

bool MenuBar::ClearHover()
{
    if (m_hoverItem == -1)
    {
        return false;
    }
    m_hoverItem = -1;
    Notify();
    return true;
}

bool MenuBar::PressItem(float x, float y)
{
    if (!m_popup.IsOpen())
    {
        return false;
    }

    if (m_submenuParent >= 0)
    {
        const int subItem = m_submenu.HitTestItem(x, y);
        if (subItem >= 0)
        {
            m_subPressedItem = subItem;
            m_subHoverItem = subItem;
            Notify();
            return true;
        }
        if (!m_submenu.Bounds().Contains(x, y))
        {
            CloseSubmenu();
        }
    }

    const int item = m_popup.HitTestItem(x, y);
    if (item >= 0)
    {
        m_hoverItem = item;
        m_pressedItem = item;
        if (m_submenuParent < 0)
        {
            OpenSubmenuIfAny(item);
        }
        Notify();
        return true;
    }
    return false;
}

bool MenuBar::ReleaseItem(float x, float y, MenuEntry* outEntry)
{
    if (m_subPressedItem >= 0)
    {
        const int pressed = m_subPressedItem;
        m_subPressedItem = -1;
        m_pressedItem = -1;
        const auto& children = m_submenu.Entries();
        const int hit = m_submenu.HitTestItem(x, y);
        // 只有按下与抬起落在同一条目上才执行。
        const bool activate = hit == pressed && hit >= 0 &&
                              hit < static_cast<int>(children.size()) &&
                              children[static_cast<size_t>(hit)].enabled;
        if (activate)
        {
            *outEntry = children[static_cast<size_t>(hit)];
        }
        Notify();
        return activate;
    }
    if (m_pressedItem >= 0)
    {
        const int pressed = m_pressedItem;
        m_pressedItem = -1;
        const auto& entries = m_popup.Entries();
        const int hit = m_popup.HitTestItem(x, y);
        // 带子菜单的父条目只负责展开，按下抬起都不执行。
        const bool parentItem =
            pressed >= 0 && pressed < static_cast<int>(entries.size()) &&
            entries[static_cast<size_t>(pressed)].HasSubmenu();
        const bool activate = !parentItem && hit == pressed && hit >= 0 &&
                              hit < static_cast<int>(entries.size()) &&
                              entries[static_cast<size_t>(hit)].enabled;
        if (activate)
        {
            *outEntry = entries[static_cast<size_t>(hit)];
        }
        Notify();
        return activate;
    }
    return false;
}

void MenuBar::ClearPress()
{
    if (m_pressedItem < 0 && m_subPressedItem < 0)
    {
        return;
    }
    m_pressedItem = -1;
    m_subPressedItem = -1;
    Notify();
}

void MenuBar::MoveHover(int direction)
{
    const auto& entries = m_popup.Entries();
    const int count = static_cast<int>(entries.size());
    if (count == 0)
    {
        return;
    }

    int index = m_hoverItem;
    for (int step = 0; step < count; ++step)
    {
        index = direction > 0 ? (index + 1) % count : (index <= 0 ? count - 1 : index - 1);
        const MenuEntry& entry = entries[static_cast<size_t>(index)];
        if (!entry.separator && entry.enabled)
        {
            m_hoverItem = index;
            Notify();
            return;
        }
    }
}

void MenuBar::MoveSubHover(int direction)
{
    const auto& entries = m_submenu.Entries();
    const int count = static_cast<int>(entries.size());
    if (count == 0)
    {
        return;
    }

    int index = m_subHoverItem;
    for (int step = 0; step < count; ++step)
    {
        index = direction > 0 ? (index + 1) % count : (index <= 0 ? count - 1 : index - 1);
        const MenuEntry& entry = entries[static_cast<size_t>(index)];
        if (!entry.separator && entry.enabled)
        {
            m_subHoverItem = index;
            Notify();
            return;
        }
    }
}

bool MenuBar::ActivateMnemonic(wchar_t letter)
{
    const wchar_t key = UpperKey(letter);
    const auto matches = [key](const MenuEntry& entry)
    {
        return !entry.separator && entry.enabled && entry.mnemonic != 0 &&
               UpperKey(entry.mnemonic) == key;
    };

    if (m_submenuParent >= 0)
    {
        for (const MenuEntry& entry : m_submenu.Entries())
        {
            if (matches(entry))
            {
                const MenuEntry copy = entry;
                Close();
                ExecuteEntry(copy);
                return true;
            }
        }
        return false;
    }

    const auto& entries = m_popup.Entries();
    for (size_t i = 0; i < entries.size(); ++i)
    {
        if (!matches(entries[i]))
        {
            continue;
        }
        if (entries[i].HasSubmenu())
        {
            m_hoverItem = static_cast<int>(i);
            OpenSubmenu(static_cast<int>(i));
        }
        else
        {
            const MenuEntry copy = entries[i];
            Close();
            ExecuteEntry(copy);
        }
        return true;
    }
    return false;
}

void MenuBar::ExecuteHovered()
{
    if (m_submenuParent >= 0)
    {
        const auto& children = m_submenu.Entries();
        if (m_subHoverItem >= 0 && m_subHoverItem < static_cast<int>(children.size()) &&
            children[static_cast<size_t>(m_subHoverItem)].enabled)
        {
            const MenuEntry entry = children[static_cast<size_t>(m_subHoverItem)];
            Close();
            ExecuteEntry(entry);
        }
        return;
    }

    const auto& entries = m_popup.Entries();
    if (m_hoverItem < 0 || m_hoverItem >= static_cast<int>(entries.size()))
    {
        return;
    }
    const MenuEntry entry = entries[static_cast<size_t>(m_hoverItem)];
    if (!entry.enabled)
    {
        return;
    }
    if (entry.HasSubmenu())
    {
        OpenSubmenu(m_hoverItem);
    }
    else
    {
        Close();
        ExecuteEntry(entry);
    }
}

bool MenuBar::HandleKey(unsigned key)
{
    if (!m_popup.IsOpen())
    {
        return HandleFocusedKey(key);
    }

    // 展开期间再按 Alt/F10：收起下拉并退出焦点，与系统菜单一致。
    if (key == key::Alt || key == key::F10)
    {
        Close();
        FocusBar(-1);
        return true;
    }

    const bool submenu = m_submenuParent >= 0;
    switch (key)
    {
    case key::Escape:
    case key::Tab:
        if (submenu)
        {
            CloseSubmenu();
            Notify();
        }
        else
        {
            Close();
        }
        return true;
    case key::Left:
        if (submenu)
        {
            CloseSubmenu();
            Notify();
        }
        else
        {
            StepBar(-1);
        }
        return true;
    case key::Right:
        if (submenu)
        {
            return true;
        }
        if (m_hoverItem >= 0)
        {
            const auto& entries = m_popup.Entries();
            if (m_hoverItem < static_cast<int>(entries.size()) &&
                entries[static_cast<size_t>(m_hoverItem)].enabled &&
                entries[static_cast<size_t>(m_hoverItem)].HasSubmenu())
            {
                OpenSubmenu(m_hoverItem);
                return true;
            }
        }
        StepBar(1);
        return true;
    case key::Up:
        if (submenu)
        {
            MoveSubHover(-1);
        }
        else
        {
            MoveHover(-1);
        }
        return true;
    case key::Down:
        if (submenu)
        {
            MoveSubHover(1);
        }
        else
        {
            MoveHover(1);
        }
        return true;
    case key::Enter:
        ExecuteHovered();
        return true;
    default:
        break;
    }

    if (key >= 'A' && key <= 'Z')
    {
        ActivateMnemonic(static_cast<wchar_t>(key));
        return true;
    }
    // F10 交给宿主做焦点切换；其余按键在菜单展开时吞掉，避免背后触发快捷键。
    return key != key::F10;
}

void MenuBar::StepBar(int direction)
{
    if (m_menuCount <= 0 || m_openIndex < 0)
    {
        return;
    }
    const int next = (m_openIndex + direction + m_menuCount) % m_menuCount;
    OpenBar(next);
}

void MenuBar::FocusBar(int index)
{
    if (index < 0 || index >= m_menuCount)
    {
        if (!m_barFocus)
        {
            return;
        }
        m_barFocus = false;
        Notify();
        return;
    }
    m_barFocus = true;
    m_barIndex = index;
    Notify();
}

void MenuBar::StepBarFocus(int direction)
{
    if (m_menuCount <= 0)
    {
        return;
    }
    m_barIndex = (m_barIndex + direction + m_menuCount) % m_menuCount;
    Notify();
}

void MenuBar::Draw(gfx::IRenderer& ui, gfx::ITextRenderer& text, const Theme& theme) const
{
    if (!m_popup.IsOpen())
    {
        return;
    }
    m_popup.Draw(ui, text, theme, m_hoverItem, m_pressedItem);
    if (m_submenu.IsOpen())
    {
        m_submenu.Draw(ui, text, theme, m_subHoverItem, m_subPressedItem);
    }
}

int MenuBar::BarIndexAt(float x, float y) const
{
    if (!m_anchor || m_menuCount <= 0)
    {
        return -1;
    }
    for (int index = 0; index < m_menuCount; ++index)
    {
        gfx::Rect bounds;
        if (m_anchor(index, &bounds) && bounds.Contains(x, y))
        {
            return index;
        }
    }
    return -1;
}

bool MenuBar::PointerOverEntry(float x, float y) const
{
    return (m_popup.IsOpen() && m_popup.HitTestItem(x, y) >= 0) ||
           (m_submenu.IsOpen() && m_submenu.HitTestItem(x, y) >= 0);
}

MenuBar::InputResult MenuBar::PointerDown(float x, float y)
{
    const int bar = BarIndexAt(x, y);
    if (!m_popup.IsOpen())
    {
        if (bar >= 0 && OpenBar(bar))
        {
            return InputResult::Consumed;
        }
        return InputResult::Ignore;
    }

    // 按在条目上：跟到抬起为止，捕获由菜单自己申请。
    if (PressItem(x, y))
    {
        if (m_capture)
        {
            m_capture(true);
        }
        return InputResult::Consumed;
    }
    if (bar >= 0)
    {
        // 点的是当前这一栏就收起来，是相邻菜单就直接换过去。
        if (bar == m_openIndex)
        {
            Close();
        }
        else
        {
            OpenBar(bar);
        }
        return InputResult::Consumed;
    }

    // 点在菜单之外：收起，这一下不再传给底下的控件。
    Close();
    return InputResult::Consumed;
}

MenuBar::InputResult MenuBar::PointerMove(float x, float y)
{
    if (!m_popup.IsOpen())
    {
        return InputResult::Ignore;
    }

    UpdateItemHover(x, y);

    // 展开期间指针滑到相邻的菜单栏按钮上：直接切过去。
    const int bar = BarIndexAt(x, y);
    if (bar >= 0)
    {
        if (bar != m_openIndex)
        {
            OpenBar(bar);
        }
        if (m_state != nullptr)
        {
            m_state->hovered = kMenuButtonBase + static_cast<WidgetId>(bar);
        }
    }
    return InputResult::Consumed;
}

MenuBar::InputResult MenuBar::PointerUp(float x, float y)
{
    if (!m_popup.IsOpen() || !HasPressed())
    {
        return InputResult::Ignore;
    }
    MenuEntry entry;
    const bool activate = ReleaseItem(x, y, &entry);
    // 释放捕获会触发丢失回调并清除按下状态，先取出待执行条目再归还。
    if (m_capture)
    {
        m_capture(false);
    }
    if (activate)
    {
        Close();
        ExecuteEntry(entry);
    }
    return InputResult::Consumed;
}

void MenuBar::PointerLeave()
{
    ClearHover();
    ClearPress();
}

bool MenuBar::HandleFocusedKey(unsigned key)
{
    if (key == key::Alt || key == key::F10)
    {
        FocusBar(m_barFocus ? -1 : 0);
        return true;
    }
    if (!m_barFocus)
    {
        return false;
    }
    switch (key)
    {
    case key::Left:
        StepBarFocus(-1);
        return true;
    case key::Right:
        StepBarFocus(1);
        return true;
    case key::Down:
        OpenBar(m_barIndex);
        MoveHover(1);
        return true;
    case key::Enter:
    case key::Space:
        OpenBar(m_barIndex);
        return true;
    case key::Escape:
        FocusBar(-1);
        return true;
    default:
        return false;
    }
}

void MenuBar::ExecuteEntry(const MenuEntry& entry)
{
    if (m_execute)
    {
        m_execute(entry.command, entry.tag);
    }
}

void MenuBar::Notify()
{
    // 「哪个菜单开着」「焦点在哪个菜单按钮上」只存这里，绘制层从共享交互状态读。
    // 宿主不再需要把这两样抄进自己的状态——菜单是它们的唯一写者。
    if (m_state != nullptr)
    {
        m_state->openMenu = m_popup.IsOpen() ? m_openIndex : -1;
        if (m_barFocus)
        {
            const int index = m_popup.IsOpen() && m_openIndex >= 0 ? m_openIndex : m_barIndex;
            m_state->focused = kMenuButtonBase + static_cast<WidgetId>(index);
        }
        else if (m_menuCount > 0 && m_state->focused >= kMenuButtonBase &&
                 m_state->focused < kMenuButtonBase + static_cast<WidgetId>(m_menuCount))
        {
            // 焦点只在菜单自己的按钮范围内回收，别处的焦点一律不碰。
            m_state->focused = kNoWidget;
        }
    }
    if (m_notify)
    {
        m_notify();
    }
}

// ---- Widget 统一事件签名 ----

bool MenuBar::OnPointerDown(const PointerInput& in)
{
    return in.button == PointerButton::Left && PointerDown(in.x, in.y) == InputResult::Consumed;
}

bool MenuBar::OnPointerMove(const PointerInput& in)
{
    return PointerMove(in.x, in.y) == InputResult::Consumed;
}

void MenuBar::OnPointerUp(const PointerInput& in)
{
    if (in.button == PointerButton::Left)
    {
        PointerUp(in.x, in.y);
    }
}

void MenuBar::OnPointerCancel()
{
    ClearPress();
}

bool MenuBar::OnKey(const KeyInput& in)
{
    return HandleKey(in.key);
}

CursorKind MenuBar::CursorAt(float x, float y) const
{
    // 只在弹层几何内由 PopupCursorAt 调用：条目上手型，背景/分隔符保持箭头。
    return PointerOverEntry(x, y) ? CursorKind::Hand : CursorKind::Arrow;
}

std::optional<CursorKind> MenuBar::PopupCursorAt(float x, float y) const
{
    if (!m_popup.IsOpen())
    {
        return std::nullopt;
    }
    const bool inPopup = m_popup.Bounds().Contains(x, y);
    const bool inSubmenu = m_submenu.IsOpen() && m_submenu.Bounds().Contains(x, y);
    if (!inPopup && !inSubmenu)
    {
        return std::nullopt;
    }
    return CursorAt(x, y);
}

void MenuBar::Draw(const WidgetDrawContext& context) const
{
    Draw(context.renderer, context.text, context.theme);
}
} // namespace ui
