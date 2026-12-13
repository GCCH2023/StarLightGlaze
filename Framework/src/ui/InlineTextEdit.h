#pragma once

#include "ui/TextEdit.h"
#include "ui/TextField.h"
#include "ui/TextInputTarget.h"
#include "ui/Widget.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace gfx
{
class ITextRenderer;
class TextRenderer;
}

namespace ui
{

struct Theme;

class InlineTextEdit final : public Widget, public TextInputTarget
{
public:
    struct Callbacks
    {
        std::function<void(uint32_t, std::wstring_view)> committed;
        std::function<void(uint32_t)> cancelled;
        std::function<void(int direction)> focusMoved;
        std::function<void(bool captured)> captureChanged;
        std::function<void(bool running)> caretTimerChanged;
        std::function<void()> invalidate;
    };

    void Configure(Callbacks callbacks) { m_callbacks = std::move(callbacks); }
    void SetDoubleClickWindow(uint32_t windowMs, int spanX, int spanY);

    void Open(uint32_t targetId, std::wstring_view text, const gfx::Rect& anchor,
              const gfx::Rect& clip, float scale, const Theme& theme,
              gfx::ITextRenderer& textRenderer);
    void Relayout(const gfx::Rect& anchor, const gfx::Rect& clip, float scale,
                  const Theme& theme, gfx::ITextRenderer& textRenderer);
    void Close();

    bool IsActive() const noexcept { return m_active; }
    uint32_t TargetId() const noexcept { return m_targetId; }
    bool Contains(float x, float y) const noexcept;
    // 浮层光标路由用：只在激活编辑区内认领，未命中返回 nullopt。
    std::optional<CursorKind> PopupCursorAt(float x, float y) const noexcept
    {
        return IsActive() && Contains(x, y) ? std::optional<CursorKind>(CursorKind::IBeam)
                                            : std::nullopt;
    }
    gfx::Rect VisibleBounds() const noexcept;
    bool HasPointerCapture() const noexcept { return m_pointerCaptured; }

    TextField* Field() noexcept { return &m_field; }
    const TextField* Field() const noexcept { return &m_field; }
    std::wstring_view Text() const noexcept { return m_field.Text(); }

    bool IsInputActive() const noexcept override { return m_active; }
    TextField* InputField() noexcept override { return &m_field; }
    const TextField* InputField() const noexcept override { return &m_field; }
    gfx::Rect InputBounds() const noexcept override { return Bounds(); }
    gfx::Rect InputCaretBounds() const override;
    void OnTextChanged() override;

    bool CaretVisible() const noexcept { return m_caretVisible; }
    void ResetCaret() noexcept { m_caretVisible = m_active; }
    void ToggleCaret() noexcept;

    bool BeginComposition() override;
    bool UpdateComposition(std::wstring_view composition) override;
    bool CommitComposition(std::wstring_view text) override;
    void ClearComposition() override;

    bool HitTest(float x, float y, const UiState&) const noexcept override;
    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput&) override;
    void OnPointerCancel() override;
    bool OnKey(const KeyInput& in) override;
    bool OnChar(wchar_t ch) override;
    void Draw(const WidgetDrawContext& context) const override;

private:
    void RequestCommit();
    void RequestCancel();
    void SetPointerCapture(bool captured);
    void RestartCaret();
    float LocalCaretX(float x) const noexcept;
    gfx::Rect ClipBounds() const noexcept;

    Callbacks m_callbacks;
    mutable TextField m_field;
    TextSelection m_selection;
    gfx::Rect m_clip;
    const Theme* m_theme = nullptr;
    gfx::ITextRenderer* m_text = nullptr;
    uint32_t m_targetId = 0;
    float m_scale = 1.0f;
    bool m_active = false;
    bool m_pointerCaptured = false;
    bool m_caretTimerRunning = false;
    bool m_caretVisible = false;
};

} // namespace ui
