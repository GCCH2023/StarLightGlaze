#pragma once

#include "gfx/Types.h"
#include "ui/ComboBox.h"
#include "ui/LayoutMetrics.h"
#include "ui/ScrollView.h"
#include "ui/Toolbar.h"
#include "ui/Widgets.h"
#include "ui/Widget.h"

#include <string_view>

namespace gfx
{
class TextRenderer;
class UiRenderer;
}

namespace ui
{

struct Theme;
class TextField;

// ---- 控件层 ----
// 交互态统一从 UiState 取，enabled 由调用方提供；禁用时不响应悬停与键盘。
struct ControlState
{
    bool enabled = true;
    bool hovered = false;
    bool pressed = false;
    bool focused = false;

    bool Interacting() const noexcept { return enabled && (hovered || pressed); }
};

ControlState QueryControl(const UiState& state, WidgetId id, bool enabled = true);

// 控件共用的键盘约定：Enter/Space 激活，方向键/Home/End 调整滑块。
bool IsControlActivationKey(unsigned key) noexcept;
bool IsSliderAdjustKey(unsigned key) noexcept;
// fine 为真（按住 Shift）时走细调步长；值域固定 0..1。
float AdjustSliderValue(unsigned key, float value, bool fine) noexcept;

// 按钮图标：矢量绘制，跟随主题色，不依赖字体回退。
enum class ControlIcon
{
    None,
    Folder,
    // 斜向路径，两端各一个锚点。
    Path,
    Plus,
    Minus,
    Eye,
    EyeOff,
    Lock,
    LockOpen,
    Check,
    // 撤销/重做：与工具栏的图形同一套笔画，两处看起来才会是一回事。
    Undo,
    Redo,
    // 剪贴蒙版：上沿一条横线（基底）+ 向下的箭头（压进去的那一层）。
    ClipMask
};

// 按钮控件：文字、图标或两者兼有。
// toggle 为保持型开关（锁定/可见性），激活时图标用强调色。
// compact 为行内紧凑外观：无常态底色，只在交互或打开时出现底纹。
class Button : public Widget
{
public:
    Button(WidgetId id, const gfx::Rect& bounds) noexcept;

    Button& SetLabel(std::wstring_view label) noexcept;
    Button& SetIcon(ControlIcon icon) noexcept;
    Button& SetToggle(bool active) noexcept;
    Button& SetCompact(bool compact) noexcept;
    Button& SetEnabled(bool enabled) noexcept;

    bool Active() const noexcept { return m_active; }

    bool HitTest(float x, float y) const noexcept;
    WidgetId HitTest(float x, float y, const UiState& state) const noexcept override;
    bool HandlesKey(unsigned key) const noexcept;
    bool OnKey(const KeyInput& in) override;
    void Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const UiState& state,
              const Theme& theme, float scale) const;
    void Draw(const WidgetDrawContext& context) const override;

private:
    std::wstring_view m_label;
    ControlIcon m_icon = ControlIcon::None;
    bool m_toggle = false;
    bool m_active = false;
    bool m_compact = false;
};

// 复选框：整行（含标签）可点击，Space 切换。
class CheckBox : public Widget
{
public:
    CheckBox(WidgetId id, const gfx::Rect& row, std::wstring_view label) noexcept;

    CheckBox& SetChecked(bool checked) noexcept;
    CheckBox& SetEnabled(bool enabled) noexcept;

    bool Checked() const noexcept { return m_checked; }

    bool HitTest(float x, float y) const noexcept;
    WidgetId HitTest(float x, float y, const UiState& state) const noexcept override;
    bool HandlesKey(unsigned key) const noexcept;
    bool OnKey(const KeyInput& in) override;
    void Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const UiState& state,
              const Theme& theme, float scale) const;
    void Draw(const WidgetDrawContext& context) const override;

private:
    std::wstring_view m_label;
    bool m_checked = false;
};

// 滑块：绘制与命中作用于整行；拖动中的高亮由调用方通过 SetDragging 告知。
class Slider : public Widget
{
public:
    Slider(WidgetId id, const gfx::Rect& row, std::wstring_view label) noexcept;

    Slider& SetValue(std::wstring_view text, float position) noexcept;
    Slider& SetDragging(bool dragging) noexcept;
    Slider& SetEnabled(bool enabled) noexcept;

    bool HitTest(float x, float y) const noexcept;
    WidgetId HitTest(float x, float y, const UiState& state) const noexcept override;
    bool HandlesKey(unsigned key) const noexcept;
    bool OnKey(const KeyInput& in) override;
    float Adjust(unsigned key, float value, bool fine) const noexcept;
    void Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const UiState& state,
              const Theme& theme, float scale) const;
    void Draw(const WidgetDrawContext& context) const override;

private:
    std::wstring_view m_label;
    std::wstring_view m_value;
    float m_position = 0.0f;
    bool m_dragging = false;
};

// ---- 交互态 ----
// 交互态优先于常态填充；idle 为无交互时的底色。
gfx::Color InteractionBackground(const UiState& state, WidgetId id, gfx::Color idle,
                                 const Theme& theme);

} // namespace ui
