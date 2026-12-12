#include "ui/PopupStack.h"

#include "gfx/Types.h"

#include <algorithm>
#include <cassert>
#include <utility>

namespace ui
{

void PopupStack::Add(Entry entry)
{
    assert(entry.owner != nullptr && entry.isOpen);
    assert(Find(entry.owner) == nullptr);
    m_entries.push_back(std::move(entry));
}

PopupStack::Entry* PopupStack::Find(const void* owner)
{
    const auto found = std::find_if(m_entries.begin(), m_entries.end(),
                                    [owner](const Entry& entry) { return entry.owner == owner; });
    return found == m_entries.end() ? nullptr : &*found;
}

const PopupStack::Entry* PopupStack::Find(const void* owner) const
{
    const auto found = std::find_if(m_entries.begin(), m_entries.end(),
                                    [owner](const Entry& entry) { return entry.owner == owner; });
    return found == m_entries.end() ? nullptr : &*found;
}

bool PopupStack::IsOpen(const Entry& entry)
{
    return entry.isOpen && entry.isOpen();
}

bool PopupStack::IsOpen(const void* owner) const
{
    const Entry* entry = Find(owner);
    return entry != nullptr && IsOpen(*entry);
}

bool PopupStack::HasOpen() const noexcept
{
    return std::any_of(m_entries.begin(), m_entries.end(),
                       [](const Entry& entry) { return IsOpen(entry); });
}

bool PopupStack::HasTransient() const noexcept
{
    return std::any_of(m_entries.begin(), m_entries.end(),
                       [](const Entry& entry) { return entry.dismissible && IsOpen(entry); });
}

bool PopupStack::HasModal() const noexcept
{
    return std::any_of(m_entries.begin(), m_entries.end(),
                       [](const Entry& entry) { return entry.modal && IsOpen(entry); });
}

bool PopupStack::SuppressesTooltip() const noexcept
{
    return std::any_of(m_entries.begin(), m_entries.end(),
                       [](const Entry& entry) { return entry.suppressesTooltip && IsOpen(entry); });
}

TextInputTarget* PopupStack::ActiveTextInputTarget() const noexcept
{
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        const Entry& entry = *it;
        if (!IsOpen(entry))
        {
            continue;
        }
        if (entry.textInput != nullptr)
        {
            return entry.textInput;
        }
        if (entry.modal)
        {
            return nullptr;
        }
    }
    return nullptr;
}

void PopupStack::CloseConflicts(const void* owner)
{
    const Entry* opened = Find(owner);
    if (opened == nullptr)
    {
        return;
    }
    for (const Entry& entry : m_entries)
    {
        if (entry.owner == owner || !IsOpen(entry) || entry.close == nullptr)
        {
            continue;
        }
        if (std::find(opened->closes.begin(), opened->closes.end(), entry.owner) !=
            opened->closes.end())
        {
            entry.close();
        }
    }
}

void PopupStack::NotifyOpened(const void* owner)
{
    CloseConflicts(owner);
}

bool PopupStack::PointerDown(const PointerInput& in)
{
    m_pointerOwner = nullptr;
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        Entry& entry = *it;
        const bool wasOpen = IsOpen(entry);
        if (!wasOpen && !entry.pointerDownWhenClosed)
        {
            continue;
        }
        const bool handled = entry.pointerDown && entry.pointerDown(in);
        if (handled || (wasOpen && entry.modal))
        {
            m_pointerOwner = entry.owner;
            if (!wasOpen && IsOpen(entry))
            {
                CloseConflicts(entry.owner);
            }
            return true;
        }
    }
    return false;
}

bool PopupStack::PointerMove(const PointerInput& in)
{
    // 按下时登记的 owner 独占后续移动：拖动期间即使有子菜单或新浮层压在上面，
    // 指针消息也必须回到最初按下者，不能被别的浮层截走。
    if (m_pointerOwner != nullptr)
    {
        for (Entry& entry : m_entries)
        {
            if (entry.owner != m_pointerOwner)
            {
                continue;
            }
            if (IsOpen(entry))
            {
                if (entry.pointerMove)
                {
                    entry.pointerMove(in);
                }
                return true;
            }
            // owner 已关闭：清掉标记，回退到按层序分发。
            m_pointerOwner = nullptr;
            break;
        }
    }
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        const Entry& entry = *it;
        if (!IsOpen(entry))
        {
            continue;
        }
        if ((entry.pointerMove && entry.pointerMove(in)) || entry.modal)
        {
            return true;
        }
    }
    return false;
}

bool PopupStack::PointerUp(const PointerInput& in)
{
    if (m_pointerOwner != nullptr)
    {
        const void* owner = m_pointerOwner;
        m_pointerOwner = nullptr;
        if (const Entry* entry = Find(owner); entry != nullptr && entry->pointerUp)
        {
            entry->pointerUp(in);
        }
        return true;
    }

    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        const Entry& entry = *it;
        if (!IsOpen(entry))
        {
            continue;
        }
        if ((entry.pointerUp && entry.pointerUp(in)) || entry.modal)
        {
            return true;
        }
    }
    return false;
}

bool PopupStack::Wheel(float wheelDelta)
{
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        const Entry& entry = *it;
        if (!IsOpen(entry))
        {
            continue;
        }
        if ((entry.wheel && entry.wheel(wheelDelta)) || entry.modal)
        {
            return true;
        }
    }
    return false;
}

std::optional<CursorKind> PopupStack::CursorAt(float x, float y) const
{
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        const Entry& entry = *it;
        if (!IsOpen(entry))
        {
            continue;
        }
        std::optional<CursorKind> cursor;
        if (entry.cursorAt)
        {
            cursor = entry.cursorAt(x, y);
        }
        if (cursor.has_value() || entry.modal)
        {
            // 模态浮层即使没有自己的光标规则，也要挡住下层。
            return cursor.value_or(CursorKind::Arrow);
        }
    }
    return std::nullopt;
}

void PopupStack::PointerLeave()
{
    for (Entry& entry : m_entries)
    {
        if (entry.pointerLeave)
        {
            entry.pointerLeave();
        }
    }
}

void PopupStack::CancelPointer()
{
    m_pointerOwner = nullptr;
    for (Entry& entry : m_entries)
    {
        if (entry.cancelPointer)
        {
            entry.cancelPointer();
        }
    }
}

void PopupStack::Dismiss()
{
    m_pointerOwner = nullptr;
    for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it)
    {
        const Entry& entry = *it;
        if (entry.dismissible && IsOpen(entry) && entry.close)
        {
            entry.close();
        }
    }
}

void PopupStack::Relayout(const gfx::Rect& windowBounds)
{
    for (const Entry& entry : m_entries)
    {
        if (entry.relayout)
        {
            entry.relayout(windowBounds);
        }
    }
}

void PopupStack::Draw(const WidgetDrawContext& context) const
{
    for (const Entry& entry : m_entries)
    {
        if (IsOpen(entry) && entry.draw)
        {
            entry.draw(context);
        }
    }
}

} // namespace ui
