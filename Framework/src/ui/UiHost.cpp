#include "ui/UiHost.h"

#include "ui/Area.h"
#include "ui/CanvasContent.h"
#include "ui/PopupStack.h"
#include "ui/Theme.h"

namespace ui
{

bool UiHost::Initialize(gfx::NativeWindow window, uint32_t width, uint32_t height, float dpiScale)
{
    if (!m_device.Initialize())
    {
        return false;
    }
    if (!m_swapChain.Initialize(m_device, window, width, height))
    {
        return false;
    }
    if (!m_ui.Initialize(m_device.Handle()))
    {
        return false;
    }
    if (!m_text.Initialize(m_device.Handle(), dpiScale))
    {
        return false;
    }
    m_dpiScale = dpiScale > 0.0f ? dpiScale : 1.0f;
    return true;
}

void UiHost::Shutdown() noexcept
{
    m_ui.Shutdown();
    m_text.Shutdown();
    m_swapChain.Shutdown();
    m_device.Shutdown();
}

void UiHost::SetDpiScale(float scale)
{
    m_dpiScale = scale > 0.0f ? scale : 1.0f;
    m_text.SetDpiScale(m_dpiScale);
}

bool UiHost::RenderFrame(const gfx::Rect& clientBounds, const gfx::Color& clearColor,
                         const FrameDraw& draw)
{
    if (!m_swapChain.IsReady() || clientBounds.IsEmpty())
    {
        return false;
    }

    const uint32_t width = static_cast<uint32_t>(clientBounds.Width());
    const uint32_t height = static_cast<uint32_t>(clientBounds.Height());

    if (width != m_swapChain.Width() || height != m_swapChain.Height())
    {
        if (!m_swapChain.Resize(width, height))
        {
            return false;
        }
    }

    if (!m_swapChain.BeginFrame(clearColor))
    {
        return false;
    }

    m_ui.BeginFrame(width, height);
    if (draw)
    {
        draw();
    }
    m_ui.EndFrame();
    m_swapChain.Present();
    return true;
}

// ---- 控件状态与命中 ----

WidgetId UiHost::HitTestAt(float x, float y) const
{
    if (m_callbacks.overlayHitTest)
    {
        const WidgetId overlay = m_callbacks.overlayHitTest(x, y, m_widgets.State());
        if (overlay != kNoWidget)
        {
            return overlay;
        }
    }
    if (m_root == nullptr)
    {
        return kNoWidget;
    }
    // 只回答"命中了哪个控件"：画布不是控件，落在视口里但没命中控件时返回 kNoWidget，
    // 由 CanvasContains 单独判定，画布因此始终是最底下的一层。
    return m_root->HitTest(x, y, m_widgets.State());
}

void UiHost::SetHovered(WidgetId id)
{
    if (m_widgets.Hovered() == id)
    {
        return;
    }
    m_widgets.SetHovered(id);
    RequestFrame();
}

bool UiHost::CycleFocus(int direction)
{
    return m_focus.Cycle(direction);
}

// ---- 画布内容 ----

bool UiHost::CanvasContains(float x, float y) const
{
    if (m_root == nullptr || m_canvas == nullptr || m_canvasArea == kNoAreaKey)
    {
        return false;
    }
    const Area* canvas = m_root->FindKey(m_canvasArea);
    return canvas != nullptr && canvas->Bounds().Contains(x, y);
}

void UiHost::DrawCanvas()
{
    if (m_canvas == nullptr || m_root == nullptr || m_canvasArea == kNoAreaKey)
    {
        return;
    }
    const Area* canvas = m_root->FindKey(m_canvasArea);
    if (canvas == nullptr)
    {
        return;
    }
    m_canvas->Draw({ m_ui, m_text, m_theme, *m_widgets.State(), canvas->Bounds(),
                     m_dpiScale });
}

// ---- 指针通用分派 ----

bool UiHost::HandlePointerMove(const PointerInput& in)
{
    // 滚轮与指针移动共用一条消息通道，但它不是"谁按下谁独占"的手势：
    // 滚动仍由应用按面板与浮层各自的规则消费。
    if (in.wheelDelta != 0.0f)
    {
        return m_app != nullptr && m_app->OnPointerMove(in);
    }
    // 层序与按下一致：浮层、认领过按下的控件先接，应用再接剩下的。
    if (m_popups != nullptr && m_popups->PointerOwner() != nullptr)
    {
        m_popups->PointerMove(in);
        return true;
    }
    if (m_pointerOwner != nullptr)
    {
        // 认领了这次按下的控件独占移动：光标离开命中区也继续收到，直到抬起。
        m_pointerOwner->OnPointerMove(in);
    }
    if (m_app != nullptr && m_app->OnPointerMove(in))
    {
        return true;
    }
    const WidgetId hit = HitTestAt(in.x, in.y);
    SetHovered(hit);
    // 画布内容是最底层：没有控件认领、又落在视口里时，事件归画布。
    if (hit == kNoWidget && CanvasContains(in.x, in.y))
    {
        m_canvas->OnPointerMove(in);
        if (m_callbacks.hovered)
        {
            m_callbacks.hovered(kNoWidget);
        }
        return true;
    }
    if (m_callbacks.hovered)
    {
        m_callbacks.hovered(hit);
    }
    return true;
}

bool UiHost::HandlePointerLeave()
{
    const bool consumed = m_app != nullptr && m_app->OnPointerLeave();
    // 指针离开窗口后不留悬停态，避免回到窗口时旧控件仍高亮。
    SetHovered(kNoWidget);
    return consumed;
}

bool UiHost::HandlePointerDown(const PointerInput& in)
{
    if (in.button != PointerButton::Left)
    {
        // 右键与中键的语义（菜单、取色、平移）仍由应用解释。
        return m_app != nullptr && m_app->OnPointerDown(in);
    }
    // 层序：浮层 → 注册控件 → 应用语义 → 通用控件状态 → 画布。
    // 浮层在最上面，开着的菜单、对话框、取色器先接这一下。
    if (m_popups != nullptr && m_popups->PointerDown(in))
    {
        return true;
    }
    // 浮层开着却没认领这一下（多点关闭浮层的路径）时，命中的控件不越过它。
    if (m_popups == nullptr || !m_popups->HasOpen())
    {
        const WidgetId hit = HitTestAt(in.x, in.y);
        // 命中项登记了控件本体时，按下直接交给控件：按压状态、拖动会话与抬起动作
        // 都归它自己，框架不再折算成"按下与抬起在同一 id 上"的通用激活。
        if (Widget* owner = m_widgets.FindWidget(hit); owner != nullptr && owner->OnPointerDown(in))
        {
            m_pointerOwner = owner;
            m_widgets.SetPressed(kNoWidget);
            m_widgets.SetFocused(hit);
            if (m_callbacks.capture)
            {
                m_callbacks.capture(true);
            }
            RequestFrame();
            return true;
        }
    }
    // 应用语义：工具、面板拖动、文字会话、图层拖动等仍在应用里判定。
    if (m_app != nullptr && m_app->OnPointerDown(in))
    {
        return true;
    }
    const WidgetId hit = HitTestAt(in.x, in.y);
    // 画布视口里的空白区域先给画布内容，认领后才占用鼠标捕获。
    if (hit == kNoWidget && CanvasContains(in.x, in.y))
    {
        m_widgets.SetPressed(kNoWidget);
        m_widgets.SetFocused(kNoWidget);
        if (m_canvas->OnPointerDown(in))
        {
            m_canvasPressed = true;
            if (m_callbacks.capture)
            {
                m_callbacks.capture(true);
            }
        }
        return true;
    }
    m_widgets.SetPressed(hit);
    m_widgets.SetFocused(hit);
    if (hit != kNoWidget && m_callbacks.capture)
    {
        m_callbacks.capture(true);
    }
    RequestFrame();
    return true;
}

bool UiHost::HandlePointerUp(const PointerInput& in)
{
    if (in.button != PointerButton::Left)
    {
        return m_app != nullptr && m_app->OnPointerUp(in);
    }
    // 认领过按下的浮层先收尾，与移动的层序保持一致。
    if (m_popups != nullptr && m_popups->PointerOwner() != nullptr)
    {
        m_popups->PointerUp(in);
        return true;
    }
    // 认领了按下的控件自己收尾：激活与否由它按自己的按压状态判定。
    if (m_pointerOwner != nullptr)
    {
        Widget* owner = m_pointerOwner;
        m_pointerOwner = nullptr;
        m_widgets.SetPressed(kNoWidget);
        if (m_callbacks.capture)
        {
            m_callbacks.capture(false);
        }
        owner->OnPointerUp(in);
        RequestFrame();
        return true;
    }
    // 画布视口或通用控件：先让应用结算自己的会话，再由框架折算激活。
    if (m_app != nullptr && m_app->OnPointerUp(in))
    {
        return true;
    }
    // 按下落在画布上：抬起也回到画布，不参与控件激活判定。
    if (m_canvasPressed)
    {
        m_canvasPressed = false;
        if (m_canvas != nullptr)
        {
            m_canvas->OnPointerUp(in);
        }
        if (m_callbacks.capture)
        {
            m_callbacks.capture(false);
        }
        return true;
    }
    const WidgetId hit = HitTestAt(in.x, in.y);
    // 只有按下与抬起落在同一个控件上才算一次激活，拖出去再松开不触发。
    const bool activate = hit != kNoWidget && hit == m_widgets.Pressed();
    m_widgets.SetPressed(kNoWidget);
    if (m_callbacks.capture)
    {
        m_callbacks.capture(false);
    }
    if (activate && m_callbacks.activated)
    {
        m_callbacks.activated(hit);
    }
    RequestFrame();
    return true;
}

void UiHost::RequestFrame()
{
    if (m_callbacks.requestFrame)
    {
        m_callbacks.requestFrame();
    }
}

// ---- WindowHostDelegate：生命周期与其余事件全部转给应用 ----

void UiHost::OnSize(uint32_t width, uint32_t height)
{
    if (m_app != nullptr)
    {
        m_app->OnSize(width, height);
    }
}

void UiHost::OnDpiChanged(uint32_t dpi, const gfx::Rect& suggestedBounds)
{
    if (m_app != nullptr)
    {
        m_app->OnDpiChanged(dpi, suggestedBounds);
    }
}

void UiHost::OnPaint()
{
    if (m_app != nullptr)
    {
        m_app->OnPaint();
    }
}

void UiHost::OnCloseRequested()
{
    if (m_app != nullptr)
    {
        m_app->OnCloseRequested();
    }
}

void UiHost::OnActivationChanged(bool active)
{
    if (m_app != nullptr)
    {
        m_app->OnActivationChanged(active);
    }
}

void UiHost::OnFocusChanged(bool focused)
{
    if (m_app != nullptr)
    {
        m_app->OnFocusChanged(focused);
    }
}

void UiHost::OnDestroy()
{
    if (m_app != nullptr)
    {
        m_app->OnDestroy();
    }
}

void UiHost::OnTimer(TimerId timer)
{
    if (m_app != nullptr)
    {
        m_app->OnTimer(timer);
    }
}

void UiHost::OnTaskWake()
{
    if (m_app != nullptr)
    {
        m_app->OnTaskWake();
    }
}

WindowChromeHit UiHost::ChromeHitTest(int clientX, int clientY) const
{
    return m_app != nullptr ? m_app->ChromeHitTest(clientX, clientY) : WindowChromeHit::Client;
}

CursorKind UiHost::CursorAt(int clientX, int clientY) const
{
    const CursorKind kind =
        m_app != nullptr ? m_app->CursorAt(clientX, clientY) : CursorKind::Arrow;
    // 宿主没有特别要求时，画布内容可以决定自己的光标。
    if (kind == CursorKind::Arrow && m_canvas != nullptr &&
        CanvasContains(static_cast<float>(clientX), static_cast<float>(clientY)))
    {
        return m_canvas->CursorAt(static_cast<float>(clientX), static_cast<float>(clientY));
    }
    return kind;
}

void UiHost::OnPointerCancel()
{
    // 认领按下的控件先作废自己的手势，再交给应用与画布收尾。
    if (m_pointerOwner != nullptr)
    {
        Widget* owner = m_pointerOwner;
        m_pointerOwner = nullptr;
        m_widgets.SetPressed(kNoWidget);
        if (m_callbacks.capture)
        {
            m_callbacks.capture(false);
        }
        owner->OnPointerCancel();
        RequestFrame();
    }
    if (m_canvasPressed)
    {
        m_canvasPressed = false;
        if (m_canvas != nullptr)
        {
            m_canvas->OnPointerCancel();
        }
        if (m_callbacks.capture)
        {
            m_callbacks.capture(false);
        }
    }
    if (m_app != nullptr)
    {
        m_app->OnPointerCancel();
    }
}

void UiHost::OnCaptureLost()
{
    // 捕获被系统收走：认领按下的控件作废自己的手势，下次按下从干净状态开始。
    if (m_pointerOwner != nullptr)
    {
        Widget* owner = m_pointerOwner;
        m_pointerOwner = nullptr;
        m_widgets.SetPressed(kNoWidget);
        owner->OnPointerCancel();
        RequestFrame();
    }
    if (m_app != nullptr)
    {
        m_app->OnCaptureLost();
    }
}

void UiHost::OnCaptureReleased()
{
    if (m_app != nullptr)
    {
        m_app->OnCaptureReleased();
    }
}

bool UiHost::OnPenPointer(const PenPointerInput& in)
{
    return m_app != nullptr && m_app->OnPenPointer(in);
}

bool UiHost::OnKeyDown(const KeyInput& in)
{
    if (m_app != nullptr && m_app->OnKeyDown(in))
    {
        return true;
    }
    // 应用没有认领的按键再交给画布内容。
    return m_canvas != nullptr && m_canvas->OnKey(in);
}

bool UiHost::OnKeyUp(const KeyInput& in)
{
    return m_app != nullptr && m_app->OnKeyUp(in);
}

bool UiHost::OnChar(wchar_t ch)
{
    return m_app != nullptr && m_app->OnChar(ch);
}

bool UiHost::HasTextInput() const
{
    return m_app != nullptr && m_app->HasTextInput();
}

gfx::Rect UiHost::TextCaretBounds() const
{
    return m_app != nullptr ? m_app->TextCaretBounds() : gfx::Rect{};
}

void UiHost::OnImeCompositionStarted()
{
    if (m_app != nullptr)
    {
        m_app->OnImeCompositionStarted();
    }
}

void UiHost::OnImeCompositionUpdated(std::wstring_view composition)
{
    if (m_app != nullptr)
    {
        m_app->OnImeCompositionUpdated(composition);
    }
}

void UiHost::OnImeCompositionResult(std::wstring_view result)
{
    if (m_app != nullptr)
    {
        m_app->OnImeCompositionResult(result);
    }
}

void UiHost::OnImeCompositionEnded()
{
    if (m_app != nullptr)
    {
        m_app->OnImeCompositionEnded();
    }
}

} // namespace ui
