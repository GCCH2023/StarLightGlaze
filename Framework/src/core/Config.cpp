#include "core/Config.h"

#include "core/Text.h"

#include <Windows.h>
#include <ShlObj.h>

#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <format>
#include <string>

namespace core
{
namespace
{
    bool ReadAllBytes(const std::wstring& path, std::string* out)
    {
        FILE* file = nullptr;
        if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || file == nullptr)
        {
            return false;
        }

        std::string data;
        char buffer[4096];
        size_t read = 0;
        while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
        {
            data.append(buffer, read);
        }
        std::fclose(file);
        *out = std::move(data);
        return true;
    }

    bool WriteAllBytes(const std::wstring& path, std::string_view text)
    {
        FILE* file = nullptr;
        if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || file == nullptr)
        {
            return false;
        }
        const size_t written = std::fwrite(text.data(), 1, text.size(), file);
        std::fclose(file);
        return written == text.size();
    }

    bool IsSpace(wchar_t ch) noexcept
    {
        return ch == L' ' || ch == L'\t';
    }

    std::wstring Trim(std::wstring_view text)
    {
        size_t begin = 0;
        size_t end = text.size();
        while (begin < end && IsSpace(text[begin]))
        {
            ++begin;
        }
        while (end > begin && IsSpace(text[end - 1]))
        {
            --end;
        }
        return std::wstring(text.substr(begin, end - begin));
    }
}

std::wstring LocalDataDirectory()
{
    std::wstring root;
    PWSTR localAppData = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr,
                                       &localAppData)) &&
        localAppData != nullptr)
    {
        root.assign(localAppData);
        CoTaskMemFree(localAppData);
    }
    else
    {
        wchar_t tempPath[MAX_PATH] = {};
        const DWORD length = GetTempPathW(MAX_PATH, tempPath);
        root.assign(length > 0 && length < MAX_PATH ? tempPath : L".");
    }

    std::wstring directory = root;
    if (!directory.empty() && directory.back() == L'\\')
    {
        directory.pop_back();
    }
    directory += L"\\StarLightGlaze";
    CreateDirectoryW(directory.c_str(), nullptr);
    return directory;
}

std::wstring WorkspacePath()
{
    std::wstring path = LocalDataDirectory();
    path += L"\\workspace.ini";
    return path;
}

const std::wstring* Config::Find(std::wstring_view key) const
{
    for (const auto& [name, value] : m_entries)
    {
        if (std::wstring_view(name) == key)
        {
            return &value;
        }
    }
    return nullptr;
}

bool Config::Load(const std::wstring& path)
{
    m_path = path;
    m_entries.clear();

    std::string bytes;
    if (!ReadAllBytes(path, &bytes))
    {
        // 首次运行时文件尚不存在，按空配置处理。
        return true;
    }

    const std::wstring text = ToUtf16(bytes);
    size_t start = 0;
    while (start <= text.size())
    {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos)
        {
            end = text.size();
        }

        std::wstring_view line(text.data() + start, end - start);
        if (!line.empty() && line.back() == L'\r')
        {
            line.remove_suffix(1);
        }

        const std::wstring trimmed = Trim(line);
        if (!trimmed.empty() && trimmed.front() != L'#')
        {
            const size_t separator = trimmed.find(L'=');
            if (separator != std::wstring::npos)
            {
                m_entries.emplace_back(Trim(std::wstring_view(trimmed).substr(0, separator)),
                                       Trim(std::wstring_view(trimmed).substr(separator + 1)));
            }
        }

        if (end == text.size())
        {
            break;
        }
        start = end + 1;
    }
    return true;
}

bool Config::Save() const
{
    if (m_path.empty())
    {
        return false;
    }

    std::wstring text = L"# StarLightGlaze configuration\n";
    for (const auto& [name, value] : m_entries)
    {
        text += name;
        text += L'=';
        text += value;
        text += L'\n';
    }
    return WriteAllBytes(m_path, ToUtf8(text));
}

bool Config::SaveTo(const std::wstring& path)
{
    m_path = path;
    return Save();
}

void Config::Set(std::wstring_view key, std::wstring_view value)
{
    for (auto& [name, existing] : m_entries)
    {
        if (std::wstring_view(name) == key)
        {
            existing.assign(value);
            return;
        }
    }
    m_entries.emplace_back(std::wstring(key), std::wstring(value));
}

void Config::SetInt(std::wstring_view key, int value)
{
    Set(key, std::format(L"{}", value));
}

void Config::SetFloat(std::wstring_view key, float value)
{
    Set(key, std::format(L"{}", value));
}

void Config::SetBool(std::wstring_view key, bool value)
{
    Set(key, value ? L"1" : L"0");
}

std::wstring Config::Get(std::wstring_view key, std::wstring_view fallback) const
{
    const std::wstring* value = Find(key);
    return value != nullptr ? *value : std::wstring(fallback);
}

int Config::GetInt(std::wstring_view key, int fallback) const
{
    const std::wstring* value = Find(key);
    if (value == nullptr || value->empty())
    {
        return fallback;
    }
    wchar_t* end = nullptr;
    const long parsed = std::wcstol(value->c_str(), &end, 10);
    return end != value->c_str() ? static_cast<int>(parsed) : fallback;
}

float Config::GetFloat(std::wstring_view key, float fallback) const
{
    const std::wstring* value = Find(key);
    if (value == nullptr || value->empty())
    {
        return fallback;
    }
    wchar_t* end = nullptr;
    const double parsed = std::wcstod(value->c_str(), &end);
    return end != value->c_str() ? static_cast<float>(parsed) : fallback;
}

bool Config::GetBool(std::wstring_view key, bool fallback) const
{
    const std::wstring* value = Find(key);
    if (value == nullptr)
    {
        return fallback;
    }
    if (*value == L"1" || *value == L"true" || *value == L"True")
    {
        return true;
    }
    if (*value == L"0" || *value == L"false" || *value == L"False")
    {
        return false;
    }
    return fallback;
}

} // namespace core
