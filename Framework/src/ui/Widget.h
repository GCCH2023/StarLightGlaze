#pragma once

#include "gfx/Types.h"
#include "ui/Input.h"
#include "ui/Widgets.h"

#include <cmath>
#include <functional>
#include <string_view>
#include <utility>

namespace gfx
{
class IRenderer;
class ITextRenderer;
class TextRenderer;
class UiRenderer;
}

namespace ui
{

struct Theme;

enum class PenPointerAction
{
    Down,
    Update,
    Up,
    Cancel,
};

struct PenPointerInput
{
    float x = 0.0f;
    float y = 0.0f;
    float pressure = 1.0f;
    int tiltX = 0;
    int tiltY = 0;
    uint32_t pointerId = 0;
    PenPointerAction action = PenPointerAction::Update;
};

struct KeyInput
{
    unsigned key = 0;
    bool shift = false;
    bool control = false;
    bool alt = false;
    bool system = false;
};

struct WidgetDrawContext
{
    gfx::IRenderer& renderer;
    gfx::ITextRenderer& text;
    const Theme& theme;
    const UiState& state;
    float scale = 1.0f;
    // 客户区矩形：需要贴边夹取的浮层（提示气泡、取色器等）用它定位。
    gfx::Rect clientBounds{};
};

class Widget
{
public:
    virtual ~Widget() = default;

    WidgetId Id() const noexcept { return m_id; }
    void SetId(WidgetId id) noexcept { m_id = id; }

    const gfx::Rect& Bounds() const noexcept { return m_bounds; }
    void SetBounds(const gfx::Rect& bounds) noexcept { m_bounds = bounds; }

    bool Enabled() const noexcept { return m_enabled; }
    void SetEnabled(bool enabled) noexcept { m_enabled = enabled; }

    // 命中测试：点与自身 bounds 同一坐标系，滚动与视图变换由调用方先算掉。
    // 默认矩形；圆形、胶囊、旋钮等由控件自己覆盖，命中形状因此跟着控件走，
    // 不必在命中表里枚举形状类型。
    virtual bool HitTest(float x, float y, const UiState&) const noexcept
    {
        return m_enabled && m_bounds.Contains(x, y);
    }

    virtual bool OnPointerDown(const PointerInput&) { return false; }
    virtual bool OnPointerMove(const PointerInput&) { return false; }
    virtual void OnPointerUp(const PointerInput&) {}
    virtual void OnPointerCancel() {}
    // 键盘激活（Enter/空格）。指针点按归控件自己的 OnPointerUp，这里只回答
    // "没有指针时这一下算什么"；默认什么都不做，由宿主的老分派继续处理。
    virtual bool Activate() { return false; }

    virtual bool OnKey(const KeyInput&) { return false; }
    virtual bool OnChar(wchar_t) { return false; }
    // 指针落在控件上时该用哪种光标；默认回答"不关心"。
    virtual CursorKind CursorAt(float, float) const { return CursorKind::Arrow; }
    virtual void Draw(const WidgetDrawContext&) const {}

protected:
    Widget() = default;
    Widget(WidgetId id, const gfx::Rect& bounds) noexcept : m_id(id), m_bounds(bounds) {}

    WidgetId m_id = kNoWidget;
    gfx::Rect m_bounds;
    bool m_enabled = true;
};

// 面板内容的一次点击：面板只报"点了哪一个"，动作由宿主决定。
using WidgetClick = void (*)(void* context, WidgetId id);

// 只有"点一下"语义的控件骨架：面板按钮、视图开关、色板格子都用它。
// 按下即认领并记下位置，抬手时指针几乎没动才回调——与框架过去
// "按下与抬起落在同一处才激活"的判定一致，拖出去松手不触发。
class ClickWidget final : public Widget
{
public:
    using Click = std::function<void()>;

    void SetClick(Click click) { m_click = std::move(click); }

    bool OnPointerDown(const PointerInput& in) override
    {
        if (!Enabled())
        {
            return false;
        }
        m_downX = in.x;
        m_downY = in.y;
        m_armed = true;
        return true;
    }

    void OnPointerUp(const PointerInput& in) override
    {
        if (!m_armed)
        {
            return;
        }
        m_armed = false;
        constexpr float kSlop = 2.0f;
        if (m_click != nullptr && std::abs(in.x - m_downX) <= kSlop &&
            std::abs(in.y - m_downY) <= kSlop)
        {
            m_click();
        }
    }

    void OnPointerCancel() override { m_armed = false; }

    // 键盘上的"这一下"与抬手点击同一份逻辑：不可用或没接动作就当没点。
    bool Activate() override
    {
        if (!Enabled() || m_click == nullptr)
        {
            return false;
        }
        m_click();
        return true;
    }

private:
    Click m_click;
    float m_downX = 0.0f;
    float m_downY = 0.0f;
    bool m_armed = false;
};

// 自己接指针的控件骨架：按下即独占，移动与抬起只投给按下的那一个。
// "改什么"仍由宿主回答，控件负责"这一下归谁"，滑轨、色轮、缩略图拖动
// 共用同一套手势，只在命中形状与回调上不同。
class PressableWidget : public Widget
{
public:
    // 以下回调收到的都是面板内容坐标（滚动偏移已由框架补上）。
    using Press = std::function<bool(float x, float y)>;
    using Drag = std::function<void(float x, float y)>;
    // cancelled 为真表示捕获被抢走或布局重排，宿主应丢弃这次改动。
    using Release = std::function<void(bool cancelled)>;

    void SetCallbacks(Press press, Drag drag, Release release)
    {
        m_press = std::move(press);
        m_drag = std::move(drag);
        m_release = std::move(release);
    }

    bool Dragging() const noexcept { return m_dragging; }

    bool OnPointerDown(const PointerInput& in) override
    {
        if (!Enabled())
        {
            return false;
        }
        // 按下即独占：之后这一块只认自己的移动与抬起，别的控件收不到。
        m_dragging = true;
        if (m_press != nullptr && m_press(in.x, in.y))
        {
            return true;
        }
        m_dragging = false;
        return false;
    }

    bool OnPointerMove(const PointerInput& in) override
    {
        if (!m_dragging)
        {
            return false;
        }
        if (m_drag != nullptr)
        {
            m_drag(in.x, in.y);
        }
        // 独占期间一律返回 true：中途划出这一块也继续由它收尾。
        return true;
    }

    void OnPointerUp(const PointerInput& in) override
    {
        if (!m_dragging)
        {
            return;
        }
        // 松手位置同样结算一次，与拖动中的语义保持一致。
        if (m_drag != nullptr)
        {
            m_drag(in.x, in.y);
        }
        m_dragging = false;
        if (m_release != nullptr)
        {
            m_release(false);
        }
    }

    void OnPointerCancel() override
    {
        m_dragging = false;
        if (m_release != nullptr)
        {
            m_release(true);
        }
    }

private:
    Press m_press;
    Drag m_drag;
    Release m_release;
    bool m_dragging = false;
};

} // namespace ui
