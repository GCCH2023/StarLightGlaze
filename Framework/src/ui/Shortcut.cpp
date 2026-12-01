#include "ui/Shortcut.h"

#include "ui/Key.h"

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

namespace ui
{
namespace
{

struct KeyName
{
    unsigned key;
    const wchar_t* name;
};

constexpr KeyName kKeyNames[] = {
    { key::Space, L"Space" },   { key::Tab, L"Tab" },       { key::Enter, L"Enter" },
    { key::Escape, L"Esc" },    { key::Backspace, L"Backspace" }, { key::Delete, L"Del" },
    { key::Insert, L"Ins" },    { key::Home, L"Home" },     { key::End, L"End" },
    { key::PageUp, L"PgUp" },    { key::PageDown, L"PgDn" },     { key::Left, L"Left" },
    { key::Right, L"Right" },   { key::Up, L"Up" },         { key::Down, L"Down" },
    { key::Equals, L"+" },    { key::Minus, L"-" },   { key::Quote, L"'" },
    { key::Grave, L"`" },       { key::LeftBracket, L"[" },       { key::RightBracket, L"]" },
    { key::Backslash, L"\\" },      { key::Semicolon, L";" },       { key::Comma, L"," },
    { key::Period, L"." },  { key::Slash, L"/" },       { key::Iso102, L"OEM 102" },
    // 'Num +' 含加号会被 ParseChord 当成分隔符，改成单词拼写保证配置能读回。
    { key::NumpadAdd, L"Num Add" },   { key::NumpadSubtract, L"Num -" }, { key::NumpadMultiply, L"Num *" },
    { key::NumpadDivide, L"Num /" },  { key::NumpadDecimal, L"Num ." },
    { key::Numpad0, L"Num 0" }, { key::Numpad1, L"Num 1" }, { key::Numpad2, L"Num 2" },
    { key::Numpad3, L"Num 3" }, { key::Numpad4, L"Num 4" }, { key::Numpad5, L"Num 5" },
    { key::Numpad6, L"Num 6" }, { key::Numpad7, L"Num 7" }, { key::Numpad8, L"Num 8" },
    { key::Numpad9, L"Num 9" }, { key::Clear, L"Clear" },   { key::CapsLock, L"CapsLock" },
    { key::NumLock, L"NumLock" }, { key::ScrollLock, L"ScrollLock" },
    { key::PrintScreen, L"PrintScreen" }, { key::Pause, L"Pause" }, { key::Menu, L"Menu" },
};

std::wstring Trim(std::wstring_view text)
{
    size_t begin = 0;
    size_t end = text.size();
    const auto space = [](wchar_t ch) { return ch == L' ' || ch == L'\t'; };
    while (begin < end && space(text[begin]))
    {
        ++begin;
    }
    while (end > begin && space(text[end - 1]))
    {
        --end;
    }
    return std::wstring(text.substr(begin, end - begin));
}

std::wstring Upper(std::wstring_view text)
{
    std::wstring result(text);
    for (wchar_t& ch : result)
    {
        ch = static_cast<wchar_t>(std::towupper(ch));
    }
    return result;
}

const wchar_t* NameOfKey(unsigned key)
{
    if (key >= 'A' && key <= 'Z')
    {
        static wchar_t buffer[2] = {};
        buffer[0] = static_cast<wchar_t>(key);
        return buffer;
    }
    if (key >= '0' && key <= '9')
    {
        static wchar_t buffer[2] = {};
        buffer[0] = static_cast<wchar_t>(key);
        return buffer;
    }
    if (key >= key::F1 && key <= key::F24)
    {
        static wchar_t buffer[8] = {};
        std::swprintf(buffer, 8, L"F%d", static_cast<int>(key - key::F1 + 1));
        return buffer;
    }
    for (const KeyName& entry : kKeyNames)
    {
        if (entry.key == key)
        {
            return entry.name;
        }
    }
    return nullptr;
}

unsigned KeyFromName(std::wstring_view name)
{
    const std::wstring upper = Upper(name);
    if (upper.size() == 1)
    {
        const wchar_t ch = upper[0];
        if ((ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9'))
        {
            return static_cast<unsigned>(ch);
        }
    }
    if (upper.size() >= 2 && upper[0] == L'F')
    {
        int index = 0;
        bool digits = true;
        for (size_t i = 1; i < upper.size(); ++i)
        {
            if (upper[i] < L'0' || upper[i] > L'9')
            {
                digits = false;
                break;
            }
            index = index * 10 + static_cast<int>(upper[i] - L'0');
        }
        if (digits && index >= 1 && index <= 24)
        {
            return static_cast<unsigned>(key::F1 + index - 1);
        }
    }
    // 未命名按键的兜底写法，保证捕获到的任意虚拟键都能落盘并读回。
    if (upper.size() > 5 && upper.compare(0, 5, L"VK_0X") == 0)
    {
        wchar_t* end = nullptr;
        const unsigned long value = std::wcstoul(upper.c_str() + 5, &end, 16);
        if (end != nullptr && *end == L'\0' && value >= 1 && value <= 0xFF)
        {
            return static_cast<unsigned>(value);
        }
    }
    for (const KeyName& entry : kKeyNames)
    {
        if (Upper(entry.name) == upper)
        {
            return entry.key;
        }
    }
    return 0;
}

// 展示文本优先查表；表里没有的键写成 VK_0xNN，避免显示为空或彼此冲突。
std::wstring KeyText(unsigned key)
{
    if (const wchar_t* name = NameOfKey(key))
    {
        return name;
    }
    wchar_t buffer[16] = {};
    std::swprintf(buffer, 16, L"VK_0x%02X", key);
    return buffer;
}

} // namespace

bool SameChord(const KeyChord& a, const KeyChord& b) noexcept
{
    if (a.key != b.key || a.ctrl != b.ctrl || a.shift != b.shift || a.alt != b.alt)
    {
        return false;
    }
    return a.key != 0 || a.literal == b.literal;
}

std::wstring FormatChord(const KeyChord& chord)
{
    if (!chord.Bound())
    {
        return chord.literal;
    }

    std::wstring text;
    if (chord.ctrl)
    {
        text += L"Ctrl+";
    }
    if (chord.shift)
    {
        text += L"Shift+";
    }
    if (chord.alt)
    {
        text += L"Alt+";
    }
    text += KeyText(chord.key);
    return text;
}

KeyChord ParseChord(std::wstring_view text)
{
    KeyChord chord;
    std::vector<std::wstring> parts;
    std::wstring current;
    for (wchar_t ch : text)
    {
        if (ch == L'+' && !current.empty())
        {
            parts.push_back(current);
            current.clear();
            continue;
        }
        current.push_back(ch);
    }
    // 末尾单独一个 '+' 表示按键本身是加号，例如 "Ctrl++" 拆成 {"Ctrl", "+"}。
    if (!current.empty())
    {
        parts.push_back(current);
    }

    if (parts.empty())
    {
        return chord;
    }

    size_t index = 0;
    for (; index < parts.size(); ++index)
    {
        const std::wstring upper = Upper(Trim(parts[index]));
        if (upper == L"CTRL" || upper == L"CONTROL")
        {
            chord.ctrl = true;
        }
        else if (upper == L"SHIFT")
        {
            chord.shift = true;
        }
        else if (upper == L"ALT")
        {
            chord.alt = true;
        }
        else
        {
            break;
        }
    }

    if (index >= parts.size())
    {
        // 只有修饰键：按展示文本保留，不参与匹配。
        chord.literal = Trim(text);
        return chord;
    }

    const std::wstring keyName = Trim(parts[index]);
    const unsigned key = KeyFromName(keyName);
    if (key == 0)
    {
        if (index == 0)
        {
            chord.literal = Trim(text);
            return chord;
        }
        return KeyChord{};
    }
    chord.key = key;
    return chord;
}

std::wstring ChordId(const KeyChord& chord)
{
    if (!chord.Bound())
    {
        return chord.literal;
    }
    // 固定顺序，保证同一组合的 id 稳定，可用于配置键与冲突表。
    std::wstring id;
    id += chord.ctrl ? L"c" : L"-";
    id += chord.shift ? L"s" : L"-";
    id += chord.alt ? L"a" : L"-";
    id += L":";
    id += Upper(KeyText(chord.key));
    return id;
}

} // namespace ui
