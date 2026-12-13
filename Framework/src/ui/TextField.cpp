#include "ui/TextField.h"

#include "gfx/TextRenderer.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ui
{
namespace
{
    constexpr size_t kHistoryLimit = 64;

    bool IsLowSurrogate(wchar_t ch) noexcept
    {
        return ch >= 0xDC00 && ch <= 0xDFFF;
    }

    bool IsHighSurrogate(wchar_t ch) noexcept
    {
        return ch >= 0xD800 && ch <= 0xDBFF;
    }
}

void TextField::SetText(std::wstring text)
{
    if (m_maxLength >= 0 && static_cast<int>(text.size()) > m_maxLength)
    {
        text.resize(static_cast<size_t>(m_maxLength));
        if (!text.empty() && IsLowSurrogate(text.back()))
        {
            text.pop_back();
        }
    }
    m_text = std::move(text);
    m_caret = static_cast<int>(m_text.size());
    m_anchor = m_caret;
    m_scrollX = 0.0f;
    // 换文本会移动光标，连续输入段就此结束。
    m_typingRun = false;
}

void TextField::Clear()
{
    SetText({});
    ClearHistory();
}

void TextField::ClearHistory()
{
    m_undo.clear();
    m_redo.clear();
    m_typingRun = false;
}

int TextField::SelectionStart() const noexcept
{
    return std::min(m_caret, m_anchor);
}

int TextField::SelectionEnd() const noexcept
{
    return std::max(m_caret, m_anchor);
}

std::wstring TextField::SelectedText() const
{
    if (!HasSelection())
    {
        return {};
    }
    const int start = SelectionStart();
    return m_text.substr(static_cast<size_t>(start),
                         static_cast<size_t>(SelectionEnd() - start));
}

void TextField::SelectAll()
{
    m_anchor = 0;
    m_caret = static_cast<int>(m_text.size());
    m_typingRun = false;
}

void TextField::SetSelection(int anchor, int caret)
{
    const int length = Length();
    m_anchor = std::clamp(anchor, 0, length);
    m_caret = std::clamp(caret, 0, length);
    m_typingRun = false;
}

void TextField::SetCaret(int index, bool extend)
{
    m_caret = std::clamp(index, 0, static_cast<int>(m_text.size()));
    if (!extend)
    {
        m_anchor = m_caret;
    }
    m_typingRun = false;
}

void TextField::MoveCaret(int direction, bool extend)
{
    const int index = direction < 0 ? PreviousBoundary(m_caret) : NextBoundary(m_caret);
    SetCaret(index, extend);
}

void TextField::MoveCaretWord(int direction, bool extend)
{
    const int target = direction < 0 ? WordStartBefore(m_caret) : NextWordStart(m_caret);
    SetCaret(target, extend);
}

void TextField::SelectWordAt(int index)
{
    const int length = Length();
    if (length == 0)
    {
        SetCaret(0);
        return;
    }
    const int at = std::clamp(index, 0, length - 1);
    const CharGroup group = GroupAt(at);
    if (group == CharGroup::Single)
    {
        SetSelection(at, NextBoundary(at));
        return;
    }

    int start = at;
    while (start > 0)
    {
        const int previous = PreviousBoundary(start);
        if (GroupAt(previous) != group)
        {
            break;
        }
        start = previous;
    }
    int end = at;
    while (end < length && GroupAt(end) == group)
    {
        end = NextBoundary(end);
    }
    SetSelection(start, end);
}

TextField::CharGroup TextField::GroupAt(int index) const noexcept
{
    if (index < 0 || index >= Length())
    {
        return CharGroup::Space;
    }
    const wchar_t ch = m_text[static_cast<size_t>(index)];
    if (ch == L' ' || ch == L'\t' || ch == 0x3000)
    {
        return CharGroup::Space;
    }
    // 表意文字、假名、谚文与代理对：一个码位就是一个可独立选中的单元。
    if ((ch >= 0x2E80 && ch <= 0x9FFF) || (ch >= 0xAC00 && ch <= 0xD7AF) ||
        (ch >= 0xD800 && ch <= 0xDFFF) || (ch >= 0xF900 && ch <= 0xFAFF))
    {
        return CharGroup::Single;
    }
    const bool wordChar =
        (ch >= L'0' && ch <= L'9') || (ch >= L'a' && ch <= L'z') ||
        (ch >= L'A' && ch <= L'Z') || ch == L'_' ||
        (ch >= 0x00C0 && ch <= 0x02FF) || (ch >= 0x0370 && ch <= 0x052F) ||
        (ch >= 0xFF10 && ch <= 0xFF19) || (ch >= 0xFF21 && ch <= 0xFF3A) ||
        (ch >= 0xFF41 && ch <= 0xFF5A);
    return wordChar ? CharGroup::Word : CharGroup::Punct;
}

int TextField::WordStartBefore(int index) const
{
    int i = std::clamp(index, 0, Length());
    while (i > 0 && GroupAt(PreviousBoundary(i)) == CharGroup::Space)
    {
        i = PreviousBoundary(i);
    }
    if (i <= 0)
    {
        return 0;
    }
    const int probe = PreviousBoundary(i);
    if (GroupAt(probe) == CharGroup::Single)
    {
        return probe;
    }
    const CharGroup group = GroupAt(probe);
    while (i > 0)
    {
        const int previous = PreviousBoundary(i);
        if (GroupAt(previous) != group)
        {
            break;
        }
        i = previous;
    }
    return i;
}

int TextField::WordEndAfter(int index) const
{
    const int length = Length();
    int i = std::clamp(index, 0, length);
    if (i >= length)
    {
        return length;
    }
    const CharGroup group = GroupAt(i);
    if (group == CharGroup::Single)
    {
        return NextBoundary(i);
    }
    while (i < length && GroupAt(i) == group)
    {
        i = NextBoundary(i);
    }
    return i;
}

int TextField::NextWordStart(int index) const
{
    int i = WordEndAfter(index);
    while (i < Length() && GroupAt(i) == CharGroup::Space)
    {
        i = NextBoundary(i);
    }
    return i;
}

int TextField::PreviousBoundary(int index) const
{
    if (index <= 0)
    {
        return 0;
    }
    --index;
    if (index > 0 && IsLowSurrogate(m_text[static_cast<size_t>(index)]) &&
        IsHighSurrogate(m_text[static_cast<size_t>(index - 1)]))
    {
        --index;
    }
    return index;
}

int TextField::NextBoundary(int index) const
{
    const int length = static_cast<int>(m_text.size());
    if (index >= length)
    {
        return length;
    }
    ++index;
    if (index < length && IsLowSurrogate(m_text[static_cast<size_t>(index)]))
    {
        ++index;
    }
    return index;
}

bool TextField::Insert(wchar_t ch)
{
    if (ch < 0x20 || ch == 0x7F)
    {
        return false;
    }
    return Insert(std::wstring_view(&ch, 1));
}

bool TextField::Insert(std::wstring_view text)
{
    std::wstring filtered;
    filtered.reserve(text.size());
    for (wchar_t ch : text)
    {
        if (ch >= 0x20 && ch != 0x7F)
        {
            filtered.push_back(ch);
        }
    }
    if (filtered.empty())
    {
        return false;
    }

    if (m_maxLength >= 0)
    {
        const int selected =
            HasSelection() ? SelectionEnd() - SelectionStart() : 0;
        const int capacity = m_maxLength - (Length() - selected);
        if (capacity <= 0)
        {
            return false;
        }
        if (static_cast<int>(filtered.size()) > capacity)
        {
            filtered.resize(static_cast<size_t>(capacity));
            if (!filtered.empty() && IsHighSurrogate(filtered.back()))
            {
                filtered.pop_back();
            }
        }
    }
    if (filtered.empty())
    {
        // 长度上限把整段都裁掉时不能动原选区，也不能留下空的撤销步。
        return false;
    }

    // 选区替换与整段粘贴各算一步；只有一个字符且未替换选区时并入连续输入段。
    const bool typing = filtered.size() == 1 && !HasSelection();
    PushHistory(typing);
    EraseSelection();
    m_text.insert(static_cast<size_t>(m_caret), filtered);
    m_caret += static_cast<int>(filtered.size());
    m_anchor = m_caret;
    m_typingRun = typing;
    return true;
}

bool TextField::Backspace()
{
    if (HasSelection())
    {
        PushHistory(false);
        EraseSelection();
        m_typingRun = false;
        return true;
    }
    if (m_caret <= 0)
    {
        return false;
    }
    PushHistory(true);
    const int previous = PreviousBoundary(m_caret);
    m_text.erase(static_cast<size_t>(previous), static_cast<size_t>(m_caret - previous));
    m_caret = previous;
    m_anchor = previous;
    m_typingRun = true;
    return true;
}

bool TextField::DeleteForward()
{
    if (HasSelection())
    {
        PushHistory(false);
        EraseSelection();
        m_typingRun = false;
        return true;
    }
    const int length = static_cast<int>(m_text.size());
    if (m_caret >= length)
    {
        return false;
    }
    PushHistory(true);
    const int next = NextBoundary(m_caret);
    m_text.erase(static_cast<size_t>(m_caret), static_cast<size_t>(next - m_caret));
    m_anchor = m_caret;
    m_typingRun = true;
    return true;
}

bool TextField::DeleteSelection()
{
    if (!HasSelection())
    {
        return false;
    }
    PushHistory(false);
    EraseSelection();
    m_typingRun = false;
    return true;
}

bool TextField::EraseSelection()
{
    if (!HasSelection())
    {
        return false;
    }
    const int start = SelectionStart();
    const int end = SelectionEnd();
    m_text.erase(static_cast<size_t>(start), static_cast<size_t>(end - start));
    m_caret = start;
    m_anchor = start;
    return true;
}

void TextField::PushHistory(bool coalesce)
{
    // 连续输入段只在第一次落一条快照，后面的单字改动沿用同一步撤销。
    if (!(coalesce && m_typingRun))
    {
        m_undo.push_back({ m_text, m_caret, m_anchor });
        if (m_undo.size() > kHistoryLimit)
        {
            m_undo.erase(m_undo.begin());
        }
    }
    m_redo.clear();
}

void TextField::Restore(const Snapshot& snapshot)
{
    m_text = snapshot.text;
    m_caret = std::clamp(snapshot.caret, 0, static_cast<int>(m_text.size()));
    m_anchor = std::clamp(snapshot.anchor, 0, static_cast<int>(m_text.size()));
    m_scrollX = 0.0f;
    m_typingRun = false;
}

bool TextField::Undo()
{
    if (m_undo.empty())
    {
        return false;
    }
    m_redo.push_back({ m_text, m_caret, m_anchor });
    if (m_redo.size() > kHistoryLimit)
    {
        m_redo.erase(m_redo.begin());
    }
    const Snapshot snapshot = std::move(m_undo.back());
    m_undo.pop_back();
    Restore(snapshot);
    return true;
}

bool TextField::Redo()
{
    if (m_redo.empty())
    {
        return false;
    }
    m_undo.push_back({ m_text, m_caret, m_anchor });
    if (m_undo.size() > kHistoryLimit)
    {
        m_undo.erase(m_undo.begin());
    }
    const Snapshot snapshot = std::move(m_redo.back());
    m_redo.pop_back();
    Restore(snapshot);
    return true;
}

void TextField::BeginComposition()
{
    m_composing = true;
    m_composition.clear();
}

void TextField::UpdateComposition(std::wstring_view composition)
{
    m_composing = true;
    m_composition.clear();
    for (wchar_t ch : composition)
    {
        if (ch >= 0x20 && ch != 0x7F)
        {
            m_composition.push_back(ch);
        }
    }
}

bool TextField::CommitComposition(std::wstring_view text)
{
    // Insert 会先删选区再插字，和预览的显示位置保持一致。
    m_composing = false;
    m_composition.clear();
    return Insert(text);
}

void TextField::ClearComposition()
{
    m_composing = false;
    m_composition.clear();
}

void TextField::SetCaretPoint(float x, float y) const noexcept
{
    m_caretPointX = x;
    m_caretPointY = y;
}

void TextField::PlaceCaretAt(float localX, gfx::ITextRenderer& text, const gfx::TextStyle& style,
                             bool extend)
{
    const int length = static_cast<int>(m_text.size());
    if (length == 0)
    {
        SetCaret(0, extend);
        return;
    }

    const float target = localX + m_scrollX;
    int best = 0;
    float bestDistance = std::abs(target);
    float width = 0.0f;
    int index = 0;
    while (index < length)
    {
        const int next = NextBoundary(index);
        width += text.MeasureWidth(
            std::wstring_view(m_text).substr(static_cast<size_t>(index),
                                             static_cast<size_t>(next - index)),
            style);
        const float distance = std::abs(width - target);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = next;
        }
        index = next;
    }
    SetCaret(best, extend);
}

void TextField::EnsureVisible(float innerWidth, gfx::ITextRenderer& text,
                              const gfx::TextStyle& style, float caretExtra) const
{
    if (innerWidth <= 0.0f)
    {
        m_scrollX = 0.0f;
        return;
    }

    const float caretOffset = CaretOffset(text, style) + caretExtra;
    const float caretWidth = std::max(1.0f, 1.5f * text.DpiScale());
    if (caretOffset - m_scrollX > innerWidth - caretWidth)
    {
        m_scrollX = caretOffset - innerWidth + caretWidth;
    }
    if (caretOffset - m_scrollX < 0.0f)
    {
        m_scrollX = caretOffset;
    }

    const float contentWidth = text.MeasureWidth(m_text, style) + caretExtra;
    m_scrollX = std::clamp(m_scrollX, 0.0f, std::max(contentWidth - innerWidth, 0.0f));
}

float TextField::CaretOffset(gfx::ITextRenderer& text, const gfx::TextStyle& style) const
{
    return text.MeasureWidth(
        std::wstring_view(m_text).substr(0, static_cast<size_t>(m_caret)), style);
}

} // namespace ui
