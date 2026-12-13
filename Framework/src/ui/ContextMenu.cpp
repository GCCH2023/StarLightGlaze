#include "ui/ContextMenu.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Key.h"
#include "ui/Theme.h"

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

void ContextMenu::Configure(ExecuteFn execute, WindowBoundsFn windowBounds, NotifyFn notify)
{
    m_execute = std::move(execute);
    m_windowBoundsFn = std::move(windowBounds);
    m_notify = std::move(notify);
}

void ContextMenu::SetVisuals(gfx::ITextRenderer* text, const Theme* theme, float scale)
{
    m_text = text;
    m_theme = theme;
    m_scale = scale > 0.0f ? scale : 1.0f;
}

void ContextMenu::Open(float x, float y, std::vector<MenuEntry> entries, float minWidth,
                       Mode mode)
{
    if (entries.empty() || m_text == nullptr || m_theme == nullptr)
    {
        return;
    }
    m_mode = mode;
    m_minWidth = minWidth;
    m_hoverItem = -1;
    m_pressedItem = -1;
    CloseSubmenu();
    // 零尺寸锚点：弹层向左/向上翻转由 Layout 自己处理。
    m_anchor = gfx::Rect{ x, y, x + 1.0f, y + 1.0f };
    m_windowBounds = m_windowBoundsFn ? m_windowBoundsFn() : gfx::Rect{};
    m_popup.Layout(m_anchor, std::move(entries), m_scale, *m_theme, *m_text, m_windowBounds,
                   MenuAnchor::Below, m_minWidth);
    Notify();
}

void ContextMenu::Close()
{
    if (!m_popup.IsOpen() && m_submenuParent < 0)
    {
        return;
    }
    m_hoverItem = -1;
    m_pressedItem = -1;
    CloseSubmenu();
    m_popup.Clear();
    Notify();
}

void ContextMenu::Relayout(const gfx::Rect& windowBounds)
{
    if (!m_popup.IsOpen() || m_text == nullptr || m_theme == nullptr)
    {
        return;
    }
    std::vector<MenuEntry> entries = m_popup.Entries();
    m_popup.Layout(m_anchor, std::move(entries), m_scale, *m_theme, *m_text, windowBounds,
                   MenuAnchor::Below, m_minWidth);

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

void ContextMenu::OpenSubmenu(int parentItem)
{
    if (!m_popup.IsOpen() || m_text == nullptr || m_theme == nullptr)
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

    m_submenu.Layout(anchor, entry.children, m_scale, *m_theme, *m_text, m_windowBounds,
                     MenuAnchor::Right);
    m_submenuParent = parentItem;
    m_subHoverItem = -1;
    m_subPressedItem = -1;
    Notify();
}

void ContextMenu::OpenSubmenuIfAny(int parentItem)
{
    const auto& entries = m_popup.Entries();
    if (parentItem >= 0 && parentItem < static_cast<int>(entries.size()) &&
        entries[static_cast<size_t>(parentItem)].enabled &&
        entries[static_cast<size_t>(parentItem)].HasSubmenu())
    {
        OpenSubmenu(parentItem);
    }
}

void ContextMenu::CloseSubmenu()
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

bool ContextMenu::HoverKeepsSubmenu(float x, float y) const
{
    // 子菜单与父条目之间留有一道缝：展开期间父弹层整体都算「还在菜单里」。
    return m_submenu.Bounds().Contains(x, y) || m_popup.Bounds().Contains(x, y);
}

void ContextMenu::UpdateItemHover(float x, float y)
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
            if (mainItem != m_submenuParent)
            {
                CloseSubmenu();
                m_hoverItem = mainItem;
                OpenSubmenuIfAny(mainItem);
                Notify();
            }
            else if (m_subHoverItem != -1)
            {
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

bool ContextMenu::ClearHover()
{
    if (m_hoverItem == -1)
    {
        return false;
    }
    m_hoverItem = -1;
    Notify();
    return true;
}

bool ContextMenu::PressItem(float x, float y)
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

bool ContextMenu::ReleaseItem(float x, float y)
{
    if (m_subPressedItem >= 0)
    {
        const int pressed = m_subPressedItem;
        m_subPressedItem = -1;
        m_pressedItem = -1;
        const auto& children = m_submenu.Entries();
        const int hit = m_submenu.HitTestItem(x, y);
        // 只有按下与抬起落在同一条目上才执行。
        if (hit == pressed && hit >= 0 && hit < static_cast<int>(children.size()) &&
            children[static_cast<size_t>(hit)].enabled)
        {
            // 执行前先收起弹层：关闭是菜单自己的职责，宿主命令不必再关心。
            const MenuEntry entry = children[static_cast<size_t>(hit)];
            Close();
            ExecuteEntry(entry);
        }
        else
        {
            if (m_mode == Mode::TextInput)
            {
                Close();
            }
            else
            {
                Notify();
            }
        }
        return true;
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
        if (!parentItem && hit == pressed && hit >= 0 &&
            hit < static_cast<int>(entries.size()) && entries[static_cast<size_t>(hit)].enabled)
        {
            const MenuEntry entry = entries[static_cast<size_t>(hit)];
            Close();
            ExecuteEntry(entry);
        }
        else if (m_mode == Mode::TextInput)
        {
            Close();
        }
        else
        {
            Notify();
        }
        return true;
    }
    return false;
}

void ContextMenu::ClearPress()
{
    if (m_pressedItem < 0 && m_subPressedItem < 0)
    {
        return;
    }
    m_pressedItem = -1;
    m_subPressedItem = -1;
    Notify();
}

ContextMenu::KeyResult ContextMenu::HandleKey(unsigned key)
{
    if (!m_popup.IsOpen())
    {
        return KeyResult::NotHandled;
    }

    const bool submenu = m_submenuParent >= 0;
    switch (key)
    {
    case key::Escape:
    case key::Tab:
    case key::F10:
        if (submenu)
        {
            CloseSubmenu();
            Notify();
        }
        else
        {
            Close();
        }
        return KeyResult::Handled;
    case key::Left:
        if (submenu)
        {
            CloseSubmenu();
            Notify();
        }
        else
        {
            Close();
        }
        return KeyResult::Handled;
    case key::Right:
        if (submenu)
        {
            return KeyResult::Handled;
        }
        if (m_hoverItem >= 0)
        {
            const auto& entries = m_popup.Entries();
            if (m_hoverItem < static_cast<int>(entries.size()) &&
                entries[static_cast<size_t>(m_hoverItem)].enabled &&
                entries[static_cast<size_t>(m_hoverItem)].HasSubmenu())
            {
                OpenSubmenu(m_hoverItem);
                return KeyResult::Handled;
            }
        }
        if (m_mode == Mode::TextInput)
        {
            Close();
        }
        return KeyResult::Handled;
    case key::Up:
        if (submenu)
        {
            MoveSubHover(-1);
        }
        else
        {
            MoveHover(-1);
        }
        return KeyResult::Handled;
    case key::Down:
        if (submenu)
        {
            MoveSubHover(1);
        }
        else
        {
            MoveHover(1);
        }
        return KeyResult::Handled;
    case key::Enter:
    case key::Space:
        // 空格只在输入框菜单里等同回车；普通右键菜单与旧行为一致，不触发执行。
        if (m_mode != Mode::TextInput)
        {
            if (key == key::Space)
            {
                return KeyResult::Handled;
            }
            ExecuteHovered();
            return KeyResult::Handled;
        }
        if (m_hoverItem >= 0 && m_hoverItem < static_cast<int>(m_popup.Entries().size()) &&
            m_popup.Entries()[static_cast<size_t>(m_hoverItem)].enabled)
        {
            ExecuteHovered();
        }
        else
        {
            Close();
        }
        return KeyResult::Handled;
    default:
        break;
    }

    if (key >= 'A' && key <= 'Z')
    {
        ActivateMnemonic(static_cast<wchar_t>(key));
        return KeyResult::Handled;
    }

    // 普通按键：输入框右键菜单要收起后把按键交回编辑框；其它菜单保持打开并吞掉，
    // 避免菜单开着时快捷键在背后触发。
    if (m_mode == Mode::TextInput)
    {
        Close();
        return KeyResult::CloseAndPassThrough;
    }
    return KeyResult::Handled;
}

void ContextMenu::MoveHover(int direction)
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

void ContextMenu::MoveSubHover(int direction)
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

bool ContextMenu::ActivateMnemonic(wchar_t letter)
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

void ContextMenu::ExecuteHovered()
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
        else if (m_mode == Mode::TextInput)
        {
            Close();
        }
        return;
    }

    const auto& entries = m_popup.Entries();
    if (m_hoverItem < 0 || m_hoverItem >= static_cast<int>(entries.size()))
    {
        return;
    }
    const MenuEntry& entry = entries[static_cast<size_t>(m_hoverItem)];
    if (!entry.enabled)
    {
        return;
    }
    if (entry.HasSubmenu())
    {
        OpenSubmenu(m_hoverItem);
        return;
    }
    const MenuEntry copy = entry;
    Close();
    ExecuteEntry(copy);
}

void ContextMenu::Draw(gfx::IRenderer& ui, gfx::ITextRenderer& text, const Theme& theme) const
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

void ContextMenu::ExecuteEntry(const MenuEntry& entry)
{
    if (m_execute)
    {
        m_execute(entry.command, entry.tag);
    }
}

void ContextMenu::Notify()
{
    if (m_notify)
    {
        m_notify();
    }
}

// ---- Widget 统一事件签名 ----

bool ContextMenu::OnPointerDown(const PointerInput& in)
{
    return in.button == PointerButton::Left && PressItem(in.x, in.y);
}

bool ContextMenu::OnPointerMove(const PointerInput& in)
{
    if (!m_popup.IsOpen())
    {
        return false;
    }
    UpdateItemHover(in.x, in.y);
    return true;
}

void ContextMenu::OnPointerUp(const PointerInput& in)
{
    if (in.button == PointerButton::Left)
    {
        ReleaseItem(in.x, in.y);
    }
}

void ContextMenu::OnPointerCancel()
{
    ClearPress();
}

bool ContextMenu::OnKey(const KeyInput& in)
{
    return HandleKey(in.key) != KeyResult::NotHandled;
}

CursorKind ContextMenu::CursorAt(float x, float y) const
{
    return (m_popup.IsOpen() && m_popup.HitTestItem(x, y) >= 0) ||
                   (m_submenu.IsOpen() && m_submenu.HitTestItem(x, y) >= 0)
               ? CursorKind::Hand
               : CursorKind::Arrow;
}

std::optional<CursorKind> ContextMenu::PopupCursorAt(float x, float y) const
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

void ContextMenu::Draw(const WidgetDrawContext& context) const
{
    Draw(context.renderer, context.text, context.theme);
}
} // namespace ui
