#pragma once

#include "gfx/Types.h"
#include "ui/Input.h"
#include "ui/Widgets.h"

#include <string_view>

namespace gfx
{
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
    gfx::UiRenderer& renderer;
    gfx::TextRenderer& text;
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

} // namespace ui
