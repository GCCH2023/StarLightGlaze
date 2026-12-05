#pragma once

#include "ui/WindowHost.h"

#include <memory>

namespace ui::platform::win32
{

class Win32WindowHost;

intptr_t DispatchWindowMessage(Win32WindowHost& host, uint32_t message,
                               uintptr_t wParam, intptr_t lParam);

class Win32WindowHost final : public WindowHost
{
public:
    friend intptr_t DispatchWindowMessage(Win32WindowHost& host, uint32_t message,
                                          uintptr_t wParam, intptr_t lParam);
    explicit Win32WindowHost(WindowHostDelegate& delegate);
    ~Win32WindowHost() override;

    bool Create(const WindowCreateOptions& options) override;
    void Destroy() override;
    void Show(bool visible) override;
    int Run() override;
    void Close() override;
    void Minimize() override;
    void ToggleMaximize() override;
    void SetTitle(std::wstring_view title) override;
    void ShowMessage(std::wstring_view message, std::wstring_view title) override;

    gfx::NativeWindow NativeWindow() const override;
    gfx::Rect ClientBounds() const override;
    uint32_t Dpi() const override;
    WindowPlacement Placement() const override;
    bool Maximized() const override;

    void SetTimer(TimerId timer, uint32_t elapsedMs) override;
    void KillTimer(TimerId timer) override;
    void Invalidate() override;
    void RefreshCursor() override;
    void Capture(bool enabled) override;
    bool HasCapture() const override;
    void PostTaskWake() override;

    KeyModifiers Modifiers() const override;
    gfx::Point CursorPosition() const override;
    uint32_t MessageTime() const override;
    uint32_t CaretBlinkTime() const override;
    uint64_t TickCount() const override;
    uint32_t DoubleClickTime() const override;
    gfx::Point DoubleClickSize() const override;
    void SyncImeWindow() override;

private:
    intptr_t Dispatch(uint32_t message, uintptr_t wParam, intptr_t lParam);

    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace ui::platform::win32
