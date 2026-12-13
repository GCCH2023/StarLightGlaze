#pragma once

#include "gfx/Device.h"
#include "gfx/SwapChain.h"
#include "gfx/TextRenderer.h"
#include "gfx/Types.h"
#include "gfx/UiRenderer.h"
#include "ui/AreaKey.h"
#include "ui/FocusManager.h"
#include "ui/Theme.h"
#include "ui/WidgetTree.h"
#include "ui/Widgets.h"
#include "ui/WindowHost.h"

#include <cstdint>
#include <functional>
#include <string_view>
#include <utility>

namespace ui
{

class Area;
class CanvasContent;
class PopupStack;

// 一帧的内容绘制：设备与交换链的起止由 UiHost 负责，
// 场景、面板与浮层的顺序由宿主给的回调决定。
using FrameDraw = std::function<void()>;

// 应用注册的语义回调：框架在通用交互里只表达"发生了什么"，
// 具体做什么仍由应用决定。
struct UiCallbacks
{
    // 按下与抬起落在同一个控件上时触发。应用按 widget id 执行动作。
    std::function<void(WidgetId)> activated;
    // 指针移动且应用没有认领时，报告当前命中项（用于工具提示等）。
    std::function<void(WidgetId)> hovered;
    // 通用按下/抬起需要占用或归还鼠标捕获。
    std::function<void(bool)> capture;
    // 状态变化后请求重绘。
    std::function<void()> requestFrame;
    // 命中根控件树之前的覆盖层（行内编辑、文档标签页等）。
    // 返回 kNoWidget 表示未命中，继续交给根控件树。
    std::function<WidgetId(float, float, const UiState&)> overlayHitTest;
};

// 框架宿主：持有渲染设备与帧、控件交互状态与焦点、主题与缩放，
// 并作为窗口委托接收系统事件；通用交互在框架内完成，
// 业务处理通过 WindowHostDelegate（应用）与 UiCallbacks 外联。
class UiHost final : private WindowHostDelegate
{
public:
    UiHost() = default;
    UiHost(const UiHost&) = delete;
    UiHost& operator=(const UiHost&) = delete;

    // 交给 Win32WindowHost 的委托视图（私有继承的对外出口）。
    WindowHostDelegate& AsDelegate() noexcept { return *this; }
    // 业务处理入口：框架未处理的事件与生命周期都转给它。
    void SetApp(WindowHostDelegate& app) noexcept { m_app = &app; }
    void SetCallbacks(UiCallbacks callbacks) { m_callbacks = std::move(callbacks); }

    bool Initialize(gfx::NativeWindow window, uint32_t width, uint32_t height, float dpiScale);
    void Shutdown() noexcept;

    void SetDpiScale(float scale);
    // 布局与文本共用同一个缩放比例；归框架持有，应用只读。
    float DpiScale() const noexcept { return m_dpiScale; }

    // 读取客户区、按需重建交换链、开始/结束一帧并呈现。
    // 返回 false 表示这一帧没有绘制（窗口最小化、重建失败或设备未就绪）。
    bool RenderFrame(const gfx::Rect& clientBounds, const gfx::Color& clearColor,
                     const FrameDraw& draw);

    gfx::Device& Gpu() noexcept { return m_device; }
    const gfx::Device& Gpu() const noexcept { return m_device; }
    // 对外只给绘制接口：具体后端（D3D11）留在实现里。
    gfx::IRenderer& Renderer() noexcept { return m_ui; }
    const gfx::IRenderer& Renderer() const noexcept { return m_ui; }
    gfx::ITextRenderer& Text() noexcept { return m_text; }
    const gfx::ITextRenderer& Text() const noexcept { return m_text; }

    // ---- 控件状态与命中 ----
    WidgetTree& Widgets() noexcept { return m_widgets; }
    const WidgetTree& Widgets() const noexcept { return m_widgets; }
    FocusManager& Focus() noexcept { return m_focus; }

    // 根控件树由应用构建，重建后重新登记；框架只读它做命中。
    void SetRoot(const Area* root) noexcept { m_root = root; }
    WidgetId HitTestAt(float x, float y) const;
    WidgetId HitTestAt(int x, int y) const
    {
        return HitTestAt(static_cast<float>(x), static_cast<float>(y));
    }
    void SetHovered(WidgetId id);
    bool CycleFocus(int direction);

    // ---- 浮层 ----
    // 浮层是框架最上面的一层：指针先交给它，未认领才轮到命中控件、应用与画布。
    // 栈本身由应用持有，框架只借用它的层序与路由。
    void SetPopupStack(PopupStack* popups) noexcept { m_popups = popups; }

    // ---- 画布内容 ----
    // 定义界面之后由应用接线：哪个叶子是主视图区、内容是谁。
    // 框架只把视口内的指针与键盘事件送到 CanvasContent，不解释其含义。
    // 主题属于界面状态：应用只决定用哪一套，由框架持有。
    void SetTheme(const Theme& theme) { m_theme = theme; }
    Theme& ThemeRef() noexcept { return m_theme; }
    const Theme& ThemeRef() const noexcept { return m_theme; }
    void SetCanvasArea(AreaKey area) noexcept { m_canvasArea = area; }
    void SetCanvasContent(CanvasContent* content) noexcept { m_canvas = content; }
    bool CanvasContains(float x, float y) const;
    // 在根控件树之后、弹层之前调用：画布内容由应用实现，顺序仍由框架约定。
    void DrawCanvas();

    // ---- 指针通用分派 ----
    // 按下、移动、抬起按同一套层序走：浮层 → 命中控件 → 应用 → 通用控件状态 → 画布。
    // 认领了这次按下的浮层或控件独占后续移动与抬起，下层收不到。
    bool HandlePointerMove(const PointerInput& in);
    bool HandlePointerLeave();
    bool HandlePointerDown(const PointerInput& in);
    bool HandlePointerUp(const PointerInput& in);

private:
    void RequestFrame();

    // ---- WindowHostDelegate ----
    void OnSize(uint32_t width, uint32_t height) override;
    void OnDpiChanged(uint32_t dpi, const gfx::Rect& suggestedBounds) override;
    void OnPaint() override;
    void OnCloseRequested() override;
    void OnActivationChanged(bool active) override;
    void OnFocusChanged(bool focused) override;
    void OnDestroy() override;
    void OnTimer(TimerId timer) override;
    void OnTaskWake() override;
    WindowChromeHit ChromeHitTest(int clientX, int clientY) const override;
    CursorKind CursorAt(int clientX, int clientY) const override;
    bool OnPointerMove(const PointerInput& in) override { return HandlePointerMove(in); }
    bool OnPointerLeave() override { return HandlePointerLeave(); }
    bool OnPointerDown(const PointerInput& in) override { return HandlePointerDown(in); }
    bool OnPointerUp(const PointerInput& in) override { return HandlePointerUp(in); }
    void OnPointerCancel() override;
    void OnCaptureLost() override;
    void OnCaptureReleased() override;
    bool OnPenPointer(const PenPointerInput& in) override;
    bool OnKeyDown(const KeyInput& in) override;
    bool OnKeyUp(const KeyInput& in) override;
    bool OnChar(wchar_t ch) override;
    bool HasTextInput() const override;
    gfx::Rect TextCaretBounds() const override;
    void OnImeCompositionStarted() override;
    void OnImeCompositionUpdated(std::wstring_view composition) override;
    void OnImeCompositionResult(std::wstring_view result) override;
    void OnImeCompositionEnded() override;

    WindowHostDelegate* m_app = nullptr;
    UiCallbacks m_callbacks;

    WidgetTree m_widgets;
    FocusManager m_focus{ m_widgets };
    const Area* m_root = nullptr;
    Theme m_theme;
    float m_dpiScale = 1.0f;
    CanvasContent* m_canvas = nullptr;
    AreaKey m_canvasArea = kNoAreaKey;
    bool m_canvasPressed = false;
    // 认领这次按下的控件：按下到抬起期间的移动与抬起都只投给它。
    Widget* m_pointerOwner = nullptr;
    // 浮层层序与路由由应用持有的栈负责，框架只借用。
    PopupStack* m_popups = nullptr;

    gfx::Device m_device;
    gfx::SwapChain m_swapChain;
    gfx::UiRenderer m_ui;
    gfx::TextRenderer m_text;
};

} // namespace ui
