#include "ui/InlineTextEdit.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/Key.h"
#include "ui/LayoutMetrics.h"
#include "ui/Theme.h"

#include <algorithm>

namespace ui
{

void InlineTextEdit::SetDoubleClickWindow(uint32_t windowMs, int spanX, int spanY)
{
    m_selection.SetDoubleClickWindow(windowMs, spanX, spanY);
}

void InlineTextEdit::Open(uint32_t targetId, std::wstring_view text,
                          const gfx::Rect& anchor, const gfx::Rect& clip, float scale,
                          const Theme& theme, gfx::TextRenderer& textRenderer)
{
    Close();
    m_targetId = targetId;
    m_active = true;
    m_field.ClearComposition();
    m_field.SetText(std::wstring(text));
    m_field.ClearHistory();
    m_field.SelectAll();
    Relayout(anchor, clip, scale, theme, textRenderer);
    RestartCaret();
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

void InlineTextEdit::Relayout(const gfx::Rect& anchor, const gfx::Rect& clip, float scale,
                              const Theme& theme, gfx::TextRenderer& textRenderer)
{
    if (!m_active)
    {
        return;
    }
    m_clip = clip;
    m_scale = scale;
    m_theme = &theme;
    m_text = &textRenderer;
    const float margin = 4.0f * scale;
    m_bounds = { anchor.left + margin * 0.5f, anchor.top + margin,
                 anchor.right - margin * 0.5f, anchor.bottom - margin };
}

void InlineTextEdit::Close()
{
    if (!m_active)
    {
        return;
    }
    m_active = false;
    m_targetId = 0;
    m_selection.End();
    const bool releaseCapture = m_pointerCaptured;
    const bool stopCaretTimer = m_caretTimerRunning;
    m_pointerCaptured = false;
    m_caretTimerRunning = false;
    m_caretVisible = false;
    m_field.ClearComposition();
    m_field.Clear();
    m_bounds = {};
    m_clip = {};
    m_theme = nullptr;
    m_text = nullptr;
    if (releaseCapture && m_callbacks.captureChanged)
    {
        m_callbacks.captureChanged(false);
    }
    if (stopCaretTimer && m_callbacks.caretTimerChanged)
    {
        m_callbacks.caretTimerChanged(false);
    }
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

gfx::Rect InlineTextEdit::ClipBounds() const noexcept
{
    if (!m_active)
    {
        return {};
    }
    const float left = std::max(m_bounds.left, m_clip.left);
    const float top = std::max(m_bounds.top, m_clip.top);
    const float right = std::min(m_bounds.right, m_clip.right);
    const float bottom = std::min(m_bounds.bottom, m_clip.bottom);
    return right > left && bottom > top ? gfx::Rect{ left, top, right, bottom }
                                        : gfx::Rect{};
}

gfx::Rect InlineTextEdit::VisibleBounds() const noexcept
{
    return ClipBounds();
}

bool InlineTextEdit::Contains(float x, float y) const noexcept
{
    return ClipBounds().Contains(x, y);
}

void InlineTextEdit::ToggleCaret() noexcept
{
    if (m_active)
    {
        m_caretVisible = !m_caretVisible;
    }
}

gfx::Rect InlineTextEdit::InputCaretBounds() const
{
    if (!m_active || m_theme == nullptr || m_text == nullptr || m_bounds.IsEmpty())
    {
        return {};
    }
    return TextFieldCaretBounds(*m_text, m_field, m_bounds, m_scale, *m_theme);
}

void InlineTextEdit::OnTextChanged()
{
    RestartCaret();
}

bool InlineTextEdit::BeginComposition()
{
    if (!m_active)
    {
        return false;
    }
    m_field.BeginComposition();
    RestartCaret();
    return true;
}

bool InlineTextEdit::UpdateComposition(std::wstring_view composition)
{
    if (!m_active)
    {
        return false;
    }
    m_field.UpdateComposition(composition);
    RestartCaret();
    return true;
}

bool InlineTextEdit::CommitComposition(std::wstring_view text)
{
    if (!m_active)
    {
        return false;
    }
    const bool changed = m_field.CommitComposition(text);
    RestartCaret();
    return changed;
}

void InlineTextEdit::ClearComposition()
{
    m_field.ClearComposition();
}

WidgetId InlineTextEdit::HitTest(float x, float y, const UiState&) const noexcept
{
    return Enabled() && Contains(x, y) ? m_id : kNoWidget;
}

float InlineTextEdit::LocalCaretX(float x) const noexcept
{
    return x - m_bounds.left - layout::kTextFieldInset * m_scale;
}

void InlineTextEdit::SetPointerCapture(bool captured)
{
    if (m_pointerCaptured == captured)
    {
        return;
    }
    m_pointerCaptured = captured;
    if (m_callbacks.captureChanged)
    {
        m_callbacks.captureChanged(captured);
    }
}

void InlineTextEdit::RestartCaret()
{
    m_caretVisible = true;
    if (!m_caretTimerRunning && m_callbacks.caretTimerChanged)
    {
        m_caretTimerRunning = true;
        m_callbacks.caretTimerChanged(true);
    }
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

void InlineTextEdit::RequestCommit()
{
    if (!m_active)
    {
        return;
    }
    const uint32_t targetId = m_targetId;
    const std::wstring text = m_field.Text();
    Close();
    if (m_callbacks.committed)
    {
        m_callbacks.committed(targetId, text);
    }
}

void InlineTextEdit::RequestCancel()
{
    if (!m_active)
    {
        return;
    }
    const uint32_t targetId = m_targetId;
    Close();
    if (m_callbacks.cancelled)
    {
        m_callbacks.cancelled(targetId);
    }
}

bool InlineTextEdit::OnPointerDown(const PointerInput& in)
{
    if (!m_active || in.button != PointerButton::Left || m_text == nullptr || m_theme == nullptr)
    {
        return false;
    }
    if (!Contains(in.x, in.y))
    {
        RequestCommit();
        return true;
    }

    m_selection.Begin(m_field, LocalCaretX(in.x), static_cast<int>(in.x),
                      static_cast<int>(in.y), *m_text, m_theme->bodyStyle, in.shift);
    SetPointerCapture(true);
    RestartCaret();
    return true;
}

bool InlineTextEdit::OnPointerMove(const PointerInput& in)
{
    if (!m_active || m_text == nullptr || m_theme == nullptr)
    {
        return false;
    }
    if (m_selection.Active() &&
        m_selection.DragTo(m_field, LocalCaretX(in.x), *m_text, m_theme->bodyStyle))
    {
        RestartCaret();
    }
    return true;
}

void InlineTextEdit::OnPointerUp(const PointerInput&)
{
    if (!m_active)
    {
        return;
    }
    m_selection.End();
    SetPointerCapture(false);
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

void InlineTextEdit::OnPointerCancel()
{
    if (!m_active)
    {
        return;
    }
    m_selection.End();
    SetPointerCapture(false);
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

bool InlineTextEdit::OnKey(const KeyInput& in)
{
    if (!m_active)
    {
        return false;
    }
    if (in.key == key::Escape)
    {
        RequestCancel();
        return true;
    }
    if (in.key == key::Enter)
    {
        RequestCommit();
        return true;
    }
    if (in.key == key::Tab)
    {
        const int direction = in.shift ? -1 : 1;
        RequestCommit();
        if (m_callbacks.focusMoved)
        {
            m_callbacks.focusMoved(direction);
        }
        return true;
    }

    const TextEditResult edit = HandleTextFieldKey(m_field, in.key, in.shift, in.control);
    if (edit.handled)
    {
        RestartCaret();
    }
    return true;
}

bool InlineTextEdit::OnChar(wchar_t ch)
{
    if (!m_active)
    {
        return false;
    }
    if (m_field.Insert(ch))
    {
        RestartCaret();
    }
    return true;
}

void InlineTextEdit::Draw(const WidgetDrawContext& context) const
{
    if (m_active)
    {
        DrawTextField(context.renderer, context.text, m_field, m_bounds, context.scale, true,
                      m_caretVisible, context.theme, &m_clip);
    }
}

} // namespace ui
