#include "app/Command.h"

#include "app/AppMetrics.h"

#include <algorithm>
#include <cwctype>

namespace app
{
namespace
{

// 绑定列表分隔符：任何按键名都不会包含 " | "，可无歧义地拆回。
constexpr const wchar_t* kChordSeparator = L" | ";

std::wstring Upper(std::wstring_view text)
{
    std::wstring result(text);
    for (wchar_t& ch : result)
    {
        ch = static_cast<wchar_t>(std::towupper(ch));
    }
    return result;
}

bool Contains(const std::wstring& haystack, const std::wstring& needle)
{
    return haystack.find(needle) != std::wstring::npos;
}

} // namespace

std::wstring JoinChords(const std::vector<ui::KeyChord>& chords)
{
    std::wstring text;
    for (const ui::KeyChord& chord : chords)
    {
        // 只作展示的组合加 '!' 前缀，避免读回时把 "Ctrl+Z" 误当成真正的绑定。
        const std::wstring label =
            chord.Bound() ? ui::FormatChord(chord) : std::wstring(L"!") + chord.literal;
        if (label.empty() || label == L"!")
        {
            continue;
        }
        if (!text.empty())
        {
            text += kChordSeparator;
        }
        text += label;
    }
    return text;
}

std::vector<ui::KeyChord> SplitChords(std::wstring_view text)
{
    std::vector<ui::KeyChord> chords;
    const std::wstring separator = kChordSeparator;
    size_t start = 0;
    while (start <= text.size())
    {
        const size_t found = text.find(separator, start);
        const size_t end = found == std::wstring_view::npos ? text.size() : found;
        std::wstring_view piece = text.substr(start, end - start);
        if (!piece.empty())
        {
            if (piece.front() == L'!')
            {
                ui::KeyChord literal;
                literal.literal = std::wstring(piece.substr(1));
                if (!literal.Empty())
                {
                    chords.push_back(std::move(literal));
                }
            }
            else
            {
                ui::KeyChord chord = ui::ParseChord(piece);
                if (!chord.Empty())
                {
                    chords.push_back(std::move(chord));
                }
            }
        }
        if (found == std::wstring_view::npos)
        {
            break;
        }
        start = found + separator.size();
    }
    return chords;
}

bool IsMenuMnemonicChord(const ui::KeyChord& chord)
{
    if (!chord.Bound() || !chord.alt)
    {
        return false;
    }
    uint32_t key = chord.key;
    if (key >= L'a' && key <= L'z')
    {
        key = key - L'a' + L'A';
    }
    for (const wchar_t mnemonic : kMenuMnemonics)
    {
        if (key == static_cast<uint32_t>(mnemonic))
        {
            return true;
        }
    }
    return false;
}

void CommandRegistry::Clear()
{
    m_commands.clear();
}

CommandInfo& CommandRegistry::Add(Command id, std::wstring key, std::wstring name,
                                  std::wstring category, std::vector<ui::KeyChord> chords)
{
    CommandInfo info;
    info.id = id;
    info.key = std::move(key);
    info.name = std::move(name);
    info.category = std::move(category);
    info.defaults = chords;
    info.chords = std::move(chords);
    m_commands.push_back(std::move(info));
    return m_commands.back();
}

const CommandInfo* CommandRegistry::Find(int id) const
{
    for (const CommandInfo& info : m_commands)
    {
        if (static_cast<int>(info.id) == id)
        {
            return &info;
        }
    }
    return nullptr;
}

CommandInfo* CommandRegistry::FindMutable(int id)
{
    for (CommandInfo& info : m_commands)
    {
        if (static_cast<int>(info.id) == id)
        {
            return &info;
        }
    }
    return nullptr;
}

bool CommandRegistry::Match(uint32_t key, bool ctrl, bool shift, bool alt, int* command) const
{
    for (const CommandInfo& info : m_commands)
    {
        for (const ui::KeyChord& chord : info.chords)
        {
            if (chord.Bound() && chord.key == key && chord.ctrl == ctrl &&
                chord.shift == shift && chord.alt == alt)
            {
                if (command != nullptr)
                {
                    *command = static_cast<int>(info.id);
                }
                return true;
            }
        }
    }
    return false;
}

std::wstring CommandRegistry::Label(int id) const
{
    const CommandInfo* info = Find(id);
    if (info == nullptr)
    {
        return {};
    }
    // 菜单与提示只展示主绑定，备用绑定留在配置里供匹配使用。
    for (const ui::KeyChord& chord : info->chords)
    {
        const std::wstring text = ui::FormatChord(chord);
        if (!text.empty())
        {
            return text;
        }
    }
    return {};
}

Command CommandRegistry::ConflictOf(const ui::KeyChord& chord, int exceptId) const
{
    if (!chord.Bound())
    {
        return Command::None;
    }
    for (const CommandInfo& info : m_commands)
    {
        if (static_cast<int>(info.id) == exceptId)
        {
            continue;
        }
        for (const ui::KeyChord& bound : info.chords)
        {
            if (ui::SameChord(bound, chord))
            {
                return info.id;
            }
        }
    }
    return Command::None;
}

Command CommandRegistry::Rebind(int id, std::vector<ui::KeyChord> chords)
{
    CommandInfo* info = FindMutable(id);
    if (info == nullptr)
    {
        return Command::None;
    }
    for (const ui::KeyChord& chord : chords)
    {
        const Command conflict = ConflictOf(chord, id);
        if (conflict != Command::None)
        {
            return conflict;
        }
    }
    info->chords = std::move(chords);
    return Command::None;
}

void CommandRegistry::ResetToDefaults(int id)
{
    if (CommandInfo* info = FindMutable(id))
    {
        info->chords = info->defaults;
    }
}

void CommandRegistry::ResetAllToDefaults()
{
    for (CommandInfo& info : m_commands)
    {
        info.chords = info.defaults;
    }
}

std::vector<const CommandInfo*> CommandRegistry::Search(std::wstring_view query) const
{
    std::vector<const CommandInfo*> hits;
    const std::wstring needle = Upper(query);
    for (const CommandInfo& info : m_commands)
    {
        if (info.id == Command::DialogConfirm || info.id == Command::DialogCancel ||
            info.id == Command::CommandPalette)
        {
            continue;
        }
        if (needle.empty() || Contains(Upper(info.name), needle) ||
            Contains(Upper(info.category), needle))
        {
            hits.push_back(&info);
        }
    }
    // 短名称优先，其次按注册顺序，保证结果稳定。
    std::stable_sort(hits.begin(), hits.end(),
                     [](const CommandInfo* a, const CommandInfo* b) {
                         if (a->name.size() != b->name.size())
                         {
                             return a->name.size() < b->name.size();
                         }
                         return static_cast<int>(a->id) < static_cast<int>(b->id);
                     });
    return hits;
}

void CommandRegistry::LoadKeymap(const core::Config& config)
{
    constexpr const wchar_t kMissing[] = L"\u0001";
    for (CommandInfo& info : m_commands)
    {
        const std::wstring key = L"key." + info.key;
        const std::wstring stored = config.Get(key, kMissing);
        if (stored == kMissing)
        {
            continue;
        }
        info.chords = SplitChords(stored);
    }
}

void CommandRegistry::SaveKeymap(core::Config& config) const
{
    for (const CommandInfo& info : m_commands)
    {
        config.Set(L"key." + info.key, JoinChords(info.chords));
    }
}

} // namespace app
