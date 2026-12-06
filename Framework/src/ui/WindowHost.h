#pragma once

#include "gfx/Types.h"
#include "ui/Widget.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace ui
{

enum class TimerId
{
    Caret,
    Tooltip,
    Autosave,
    // 选区边界走马灯：只在有可见边界时运转，停止后不再占定时器。
    SelectionAnts,
    // 喷枪喷雾：按住期间按固定节拍在光标处落一簇颗粒。
    Airbrush,
};

enum class WindowChromeHit
{
    Client,
    Caption,
    Fixed,
};

struct WindowCreateOptions
{
    std::wstring title;
    std::wstring className;
    int defaultClientWidth = 1280;
    int defaultClientHeight = 800;
    int minClientWidth = 640;
    int minClientHeight = 480;
    bool hasSavedBounds = false;
    gfx::Rect savedBounds;
    bool maximized = false;
    bool visible = true;
};

struct WindowPlacement
{
    bool valid = false;
    gfx::Rect bounds;
    bool maximized = false;
};

struct KeyModifiers
{
    bool shift = false;
    bool control = false;
    bool alt = false;
};

class WindowHostDelegate
{
public:
    virtual ~WindowHostDelegate() = default;

    virtual void OnSize(uint32_t, uint32_t) {}
    virtual void OnDpiChanged(uint32_t, const gfx::Rect&) {}
    virtual void OnPaint() {}
    virtual void OnCloseRequested() {}
    virtual void OnActivationChanged(bool) {}
    virtual void OnFocusChanged(bool) {}
    virtual void OnDestroy() {}
    virtual void OnTimer(TimerId) {}
    virtual void OnTaskWake() {}

    virtual WindowChromeHit ChromeHitTest(int clientX, int clientY) const
    {
        (void)clientX;
        (void)clientY;
        return WindowChromeHit::Client;
    }
    virtual CursorKind CursorAt(int clientX, int clientY) const
    {
        (void)clientX;
        (void)clientY;
        return CursorKind::Arrow;
    }

    virtual bool OnPointerMove(const PointerInput&) { return false; }
    virtual bool OnPointerLeave() { return false; }
    virtual bool OnPointerDown(const PointerInput&) { return false; }
    virtual bool OnPointerUp(const PointerInput&) { return false; }
    virtual void OnPointerCancel() {}
    // 捕获被别的窗口拿走：进行中的交互要按"意外中断"收尾。
    virtual void OnCaptureLost() {}
    // 宿主自己调 Capture(false) 放掉捕获：发起方正在自己的流程里收尾，
    // 这里只做轻量清理（例如清掉残留的按下态），不能重扫会话。
    virtual void OnCaptureReleased() {}
    virtual bool OnPenPointer(const PenPointerInput&) { return false; }

    virtual bool OnKeyDown(const KeyInput&) { return false; }
    virtual bool OnKeyUp(const KeyInput&) { return false; }
    virtual bool OnChar(wchar_t) { return false; }

    virtual bool HasTextInput() const { return false; }
    virtual gfx::Rect TextCaretBounds() const { return {}; }
    virtual void OnImeCompositionStarted() {}
    virtual void OnImeCompositionUpdated(std::wstring_view) {}
    virtual void OnImeCompositionResult(std::wstring_view) {}
    virtual void OnImeCompositionEnded() {}
};

class WindowHost
{
public:
    virtual ~WindowHost() = default;

    virtual bool Create(const WindowCreateOptions& options) = 0;
    virtual void Destroy() = 0;
    virtual void Show(bool visible) = 0;
    virtual int Run() = 0;
    virtual void Close() = 0;
    virtual void Minimize() = 0;
    virtual void ToggleMaximize() = 0;
    virtual void SetTitle(std::wstring_view title) = 0;
    virtual void ShowMessage(std::wstring_view message, std::wstring_view title) = 0;

    virtual gfx::NativeWindow NativeWindow() const = 0;
    virtual gfx::Rect ClientBounds() const = 0;
    virtual uint32_t Dpi() const = 0;
    virtual WindowPlacement Placement() const = 0;
    virtual bool Maximized() const = 0;

    virtual void SetTimer(TimerId timer, uint32_t elapsedMs) = 0;
    virtual void KillTimer(TimerId timer) = 0;
    virtual void Invalidate() = 0;
    // 立即按当前位置重设光标：右键取色这类“按下就要换形态”的操作不等鼠标移动。
    virtual void RefreshCursor() = 0;
    virtual void Capture(bool enabled) = 0;
    virtual bool HasCapture() const = 0;
    virtual void PostTaskWake() = 0;

    virtual KeyModifiers Modifiers() const = 0;
    virtual gfx::Point CursorPosition() const = 0;
    virtual uint32_t MessageTime() const = 0;
    virtual uint32_t CaretBlinkTime() const = 0;
    virtual uint64_t TickCount() const = 0;
    virtual uint32_t DoubleClickTime() const = 0;
    virtual gfx::Point DoubleClickSize() const = 0;
    virtual void SyncImeWindow() = 0;
};

std::unique_ptr<WindowHost> CreateWin32WindowHost(WindowHostDelegate& delegate);

} // namespace ui
