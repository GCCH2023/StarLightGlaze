#pragma once

#include "gfx/Types.h"

#include <string_view>

namespace ui
{

class TextField;

class TextInputTarget
{
public:
    virtual ~TextInputTarget() = default;

    virtual bool IsInputActive() const noexcept = 0;
    virtual TextField* InputField() noexcept = 0;
    virtual const TextField* InputField() const noexcept = 0;
    virtual gfx::Rect InputBounds() const noexcept = 0;
    virtual gfx::Rect InputCaretBounds() const = 0;
    virtual bool OnChar(wchar_t ch) = 0;
    virtual bool BeginComposition() = 0;
    virtual bool UpdateComposition(std::wstring_view composition) = 0;
    virtual bool CommitComposition(std::wstring_view text) = 0;
    virtual void ClearComposition() = 0;
    virtual void OnTextChanged() = 0;
};

} // namespace ui
