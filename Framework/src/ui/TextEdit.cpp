#include "ui/TextEdit.h"

#include "ui/Clipboard.h"
#include "ui/Key.h"

#include <chrono>
#include <cstdlib>
#include <cstring>

namespace ui
{
namespace
{
    std::wstring KeepDigits(std::wstring text, bool allowSign)
    {
        std::wstring digits;
        digits.reserve(text.size());
        for (const wchar_t ch : text)
        {
            if (ch >= L'0' && ch <= L'9')
            {
                digits.push_back(ch);
            }
        }
        // 负号只认原始文本开头（忽略空白）的那一个："-20" 是负数，
        // "8-9" 只是两个数字，不能因为中间夹了减号就把结果改成负数。
        if (allowSign && !digits.empty())
        {
            const size_t first = text.find_first_not_of(L" \t\r\n");
            if (first != std::wstring::npos && text[first] == L'-')
            {
                digits.insert(digits.begin(), L'-');
            }
        }
        return digits;
    }
}

TextEditResult HandleTextFieldKey(TextField& field, unsigned key, bool shift, bool control,
                                  const TextEditOptions& options)
{
    TextEditResult result;
    switch (key)
    {
    case key::Left:
    case key::Right:
        // Ctrl 按词跳，Shift 扩展选区。单字符移动也必须能被认领：不认领时
        // 方向键会漏到列表去，光标不动、列表滚走——看起来像"输入框没反应"。
        if (control)
        {
            field.MoveCaretWord(key == key::Left ? -1 : 1, shift);
        }
        else
        {
            field.MoveCaret(key == key::Left ? -1 : 1, shift);
        }
        result.handled = true;
        break;
    case key::Home:
        field.SetCaret(0, shift);
        result.handled = true;
        break;
    case key::End:
        field.SetCaret(field.Length(), shift);
        result.handled = true;
        break;
    case key::Backspace:
    case key::Delete:
        if (!control)
        {
            result.changed = key == key::Backspace ? field.Backspace() : field.DeleteForward();
        }
        else if (field.HasSelection())
        {
            // 有选区时 Ctrl+Delete 与 Delete 同义：用户已经指明了要删哪一段，
            // 再按词扩展一次会把选区外的字也吃掉。
            result.changed = field.DeleteSelection();
        }
        else
        {
            field.MoveCaretWord(key == key::Backspace ? -1 : 1, true);
            result.changed = field.DeleteSelection();
        }
        result.handled = true;
        break;
    default:
        break;
    }

    if (result.handled || !control)
    {
        return result;
    }

    // 以下只在按住 Ctrl 时成立。普通字母必须留给 WM_CHAR：在这里插字会让
    // 每个字符进来两次（一次按键、一次字符消息），而屏幕上看起来"只是打快了"。
    switch (key)
    {
    case 'A':
        field.SelectAll();
        result.handled = true;
        break;
    case 'C':
        if (options.clipboard)
        {
            CopySelection(field);
            result.handled = true;
        }
        break;
    case 'X':
        if (options.clipboard)
        {
            result.changed = CutSelection(field);
            result.handled = true;
        }
        break;
    case 'V':
        if (options.clipboard)
        {
            std::wstring text;
            if (!ReadClipboardText(&text))
            {
                result.pasteFailed = true;
            }
            else
            {
                if (options.digitsOnly)
                {
                    text = KeepDigits(std::move(text), options.allowSign);
                    // 过滤后为空（复制的是纯文字或 "px"）与剪贴板本身为空是两件事，
                    // 但对用户是同一句"这里没有能粘进去的东西"。
                    result.pasteFailed = text.empty();
                }
                result.changed = !text.empty() && field.Insert(text);
            }
            result.handled = true;
        }
        break;
    case 'Z':
        if (options.history)
        {
            result.changed = shift ? field.Redo() : field.Undo();
            result.handled = true;
        }
        break;
    case 'Y':
        if (options.history)
        {
            result.changed = field.Redo();
            result.handled = true;
        }
        break;
    default:
        break;
    }
    return result;
}

bool TextSelection::Begin(TextField& field, float caretX, int clickX, int clickY,
                          gfx::ITextRenderer& text, const gfx::TextStyle& style, bool shift,
                          unsigned long long nowMs)
{
    if (nowMs == 0)
    {
        // 单调时钟：系统时间被改也不影响连击计数。
        nowMs = static_cast<unsigned long long>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }

    // 连击自己累计：窗口类没开 CS_DBLCLKS 时系统根本不发 WM_LBUTTONDBLCLK，
    // 指望那条消息就等于"双击选词永远不生效"。时窗与范围默认按常见桌面设定，
    // 宿主可以用系统参数覆盖，让手感与用户在别的程序里养成的节奏一致。
    const long long elapsed =
        static_cast<long long>(nowMs) - static_cast<long long>(m_lastClickMs);
    const bool repeated = m_clickCount > 0 && elapsed >= 0 &&
                          elapsed <= static_cast<long long>(m_windowMs) &&
                          std::abs(clickX - m_lastClickX) <= m_spanX &&
                          std::abs(clickY - m_lastClickY) <= m_spanY;
    m_clickCount = repeated ? m_clickCount + 1 : 1;
    if (m_clickCount > 3)
    {
        // 三击之后回到单击：连点四下不该选成四个词，也不该一直全选。
        m_clickCount = 1;
    }
    m_lastClickMs = nowMs;
    m_lastClickX = clickX;
    m_lastClickY = clickY;

    if (m_clickCount == 3)
    {
        field.SelectAll();
    }
    else if (m_clickCount == 2)
    {
        // 先定位再按词扩：SelectWordAt 以光标所在字符为准，不先定位会选到上一次
        // 光标附近的词——双击看起来"选错了一个词"。
        field.PlaceCaretAt(caretX, text, style);
        field.SelectWordAt(field.Caret());
    }
    else
    {
        // 单击折叠选区（PlaceCaretAt 非 extend 时 anchor=caret）；Shift+单击
        // 固定原 anchor，只把活动端移过来。
        field.PlaceCaretAt(caretX, text, style, shift);
    }

    m_field = &field;
    return true;
}

bool TextSelection::DragTo(TextField& field, float caretX, gfx::ITextRenderer& text,
                           const gfx::TextStyle& style)
{
    if (m_field != &field)
    {
        return false;
    }
    field.PlaceCaretAt(caretX, text, style, true);
    return true;
}

bool CopySelection(TextField& field)
{
    const std::wstring selected = field.SelectedText();
    // 没有选区就什么都不做：把整行塞进剪贴板会悄悄改掉用户剪贴板里的东西，
    // 而他只是想让光标后退一格。
    return !selected.empty() && CopyTextToClipboard(selected);
}

bool CutSelection(TextField& field)
{
    // 先复制成功再删：复制失败时删掉等于凭空吞掉用户的字。
    return CopySelection(field) && field.DeleteSelection();
}

bool PasteInto(TextField& field, bool digitsOnly, bool allowSign)
{
    std::wstring text;
    if (!ReadClipboardText(&text))
    {
        return false;
    }
    if (digitsOnly)
    {
        text = KeepDigits(std::move(text), allowSign);
    }
    // Insert 自己会滤掉控制字符并遵守长度上限，粘贴不必另写一份规则。
    return field.Insert(text);
}

} // namespace ui
