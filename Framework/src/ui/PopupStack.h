#pragma once

#include "ui/Input.h"
#include "ui/Widget.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace gfx
{
struct Rect;
}

namespace ui
{

class TextInputTarget;

// 非拥有式浮层协调器：控件保留自身状态，栈只负责层级、路由与生命周期。
class PopupStack final
{
public:
    struct Entry
    {
        const void* owner = nullptr;
        std::vector<const void*> closes;
        bool modal = false;
        bool dismissible = true;
        bool suppressesTooltip = true;
        bool pointerDownWhenClosed = false;
        TextInputTarget* textInput = nullptr;

        std::function<bool()> isOpen;
        std::function<void()> close;
        std::function<bool(const PointerInput&)> pointerDown;
        std::function<bool(const PointerInput&)> pointerMove;
        std::function<bool(const PointerInput&)> pointerUp;
        std::function<void()> cancelPointer;
        std::function<bool(float wheelDelta)> wheel;
        std::function<void()> pointerLeave;
        // 光标与指针事件共用同一套浮层 z-order：返回 nullopt 表示本浮层不认领该坐标。
        std::function<std::optional<CursorKind>(float x, float y)> cursorAt;
        std::function<void(const gfx::Rect& windowBounds)> relayout;
        std::function<void(const WidgetDrawContext&)> draw;
    };

    void Add(Entry entry);

    template <typename OpenFn>
    void Open(const void* owner, OpenFn&& open)
    {
        CloseConflicts(owner);
        std::forward<OpenFn>(open)();
    }

    void NotifyOpened(const void* owner);

    bool IsOpen(const void* owner) const;
    bool HasOpen() const noexcept;
    bool HasTransient() const noexcept;
    bool HasModal() const noexcept;
    bool SuppressesTooltip() const noexcept;
    const void* PointerOwner() const noexcept { return m_pointerOwner; }
    TextInputTarget* ActiveTextInputTarget() const noexcept;

    bool PointerDown(const PointerInput& in);
    bool PointerMove(const PointerInput& in);
    bool PointerUp(const PointerInput& in);
    bool Wheel(float wheelDelta);
    std::optional<CursorKind> CursorAt(float x, float y) const;
    void PointerLeave();
    void CancelPointer();
    void Dismiss();

    void Relayout(const gfx::Rect& windowBounds);
    void Draw(const WidgetDrawContext& context) const;

private:
    Entry* Find(const void* owner);
    const Entry* Find(const void* owner) const;
    static bool IsOpen(const Entry& entry);
    void CloseConflicts(const void* owner);

    std::vector<Entry> m_entries;
    const void* m_pointerOwner = nullptr;
};

} // namespace ui
