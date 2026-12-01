#include "ui/TextInputSession.h"

#include "ui/PopupStack.h"
#include "ui/TextField.h"

#include <utility>

namespace ui
{

TextInputSession::TextInputSession(const PopupStack& popups, TextInputTarget* fallback) noexcept
    : m_popups(popups), m_fallback(fallback)
{
}

TextInputTarget* TextInputSession::ResolveTarget() const noexcept
{
    TextInputTarget* target = m_popups.ActiveTextInputTarget();
    if (target != nullptr)
    {
        return target->IsInputActive() ? target : nullptr;
    }
    if (m_popups.HasModal())
    {
        return nullptr;
    }
    return m_fallback != nullptr && m_fallback->IsInputActive() ? m_fallback : nullptr;
}

TextInputTarget* TextInputSession::Resolve() noexcept
{
    TextInputTarget* target = ResolveTarget();
    TextField* field = target != nullptr ? target->InputField() : nullptr;
    if (m_composing != nullptr && (target != m_composing || field != m_composingField))
    {
        CancelComposition();
    }
    return target;
}

TextInputTarget* TextInputSession::ActiveTarget() noexcept
{
    return Resolve();
}

const TextInputTarget* TextInputSession::ActiveTarget() const noexcept
{
    return ResolveTarget();
}

TextField* TextInputSession::ActiveField() noexcept
{
    TextInputTarget* target = Resolve();
    return target != nullptr ? target->InputField() : nullptr;
}

const TextField* TextInputSession::ActiveField() const noexcept
{
    const TextInputTarget* target = ResolveTarget();
    return target != nullptr ? target->InputField() : nullptr;
}

gfx::Rect TextInputSession::ActiveBounds() const noexcept
{
    const TextInputTarget* target = ResolveTarget();
    return target != nullptr ? target->InputBounds() : gfx::Rect{};
}

bool TextInputSession::HasInput() const noexcept
{
    return ActiveField() != nullptr;
}

gfx::Rect TextInputSession::CaretBounds() const
{
    const TextInputTarget* target = ResolveTarget();
    return target != nullptr ? target->InputCaretBounds() : gfx::Rect{};
}

bool TextInputSession::OnChar(wchar_t ch)
{
    TextInputTarget* target = Resolve();
    return target != nullptr && target->OnChar(ch);
}

TextEditResult TextInputSession::HandleKey(unsigned key, bool shift, bool control,
                                           const TextEditOptions& options)
{
    TextInputTarget* target = Resolve();
    if (target == nullptr)
    {
        return {};
    }
    TextField* field = target->InputField();
    if (field == nullptr)
    {
        return {};
    }
    TextEditResult result = HandleTextFieldKey(*field, key, shift, control, options);
    if (result.handled && result.changed)
    {
        target->OnTextChanged();
    }
    return result;
}

bool TextInputSession::BeginComposition()
{
    CancelComposition();
    TextInputTarget* target = Resolve();
    TextField* field = target != nullptr ? target->InputField() : nullptr;
    if (field == nullptr || !target->BeginComposition())
    {
        return false;
    }
    m_composing = target;
    m_composingField = field;
    return true;
}

bool TextInputSession::UpdateComposition(std::wstring_view composition)
{
    TextInputTarget* target = Resolve();
    TextField* field = target != nullptr ? target->InputField() : nullptr;
    if (m_composing == nullptr || target != m_composing || field != m_composingField)
    {
        CancelComposition();
        return false;
    }
    return m_composing->UpdateComposition(composition);
}

bool TextInputSession::CommitComposition(std::wstring_view text)
{
    TextInputTarget* target = std::exchange(m_composing, nullptr);
    TextField* field = std::exchange(m_composingField, nullptr);
    if (target == nullptr || field == nullptr || ResolveTarget() != target ||
        target->InputField() != field)
    {
        if (field != nullptr)
        {
            field->ClearComposition();
        }
        if (target != nullptr && target->InputField() == field)
        {
            target->ClearComposition();
        }
        return false;
    }
    return target->CommitComposition(text);
}

void TextInputSession::CancelComposition()
{
    TextInputTarget* target = std::exchange(m_composing, nullptr);
    TextField* field = std::exchange(m_composingField, nullptr);
    if (field != nullptr)
    {
        field->ClearComposition();
    }
    if (target != nullptr && target->InputField() == field)
    {
        target->ClearComposition();
    }
}

} // namespace ui
