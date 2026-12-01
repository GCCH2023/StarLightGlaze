#pragma once

#include "gfx/Types.h"
#include "ui/TextEdit.h"
#include "ui/TextInputTarget.h"

namespace ui
{

class PopupStack;
class TextField;

class TextInputSession final
{
public:
    TextInputSession(const PopupStack& popups, TextInputTarget* fallback) noexcept;

    TextInputTarget* ActiveTarget() noexcept;
    const TextInputTarget* ActiveTarget() const noexcept;
    TextField* ActiveField() noexcept;
    const TextField* ActiveField() const noexcept;
    gfx::Rect ActiveBounds() const noexcept;
    bool HasInput() const noexcept;
    gfx::Rect CaretBounds() const;

    bool OnChar(wchar_t ch);
    TextEditResult HandleKey(unsigned key, bool shift, bool control,
                             const TextEditOptions& options = {});

    bool BeginComposition();
    bool UpdateComposition(std::wstring_view composition);
    bool CommitComposition(std::wstring_view text);
    void CancelComposition();

private:
    TextInputTarget* Resolve() noexcept;
    TextInputTarget* ResolveTarget() const noexcept;

    const PopupStack& m_popups;
    TextInputTarget* m_fallback;
    TextInputTarget* m_composing = nullptr;
    TextField* m_composingField = nullptr;
};

} // namespace ui
