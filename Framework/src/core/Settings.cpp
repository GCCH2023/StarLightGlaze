#include "core/Settings.h"

#include "core/Log.h"
#include "core/Text.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <format>

namespace core
{
namespace
{
// 浮点数用 6 位有效数字写盘：这类值多是 [0,1] 的滑杆位置，
// 这个精度足够往返，又不会写出 0.180000007 这种尾数。
constexpr int kFloatDigits = 6;
} // namespace

std::wstring FormatInt(int value)
{
    return std::format(L"{}", value);
}

std::wstring FormatFloat(float value)
{
    return std::format(L"{:.{}g}", value, kFloatDigits);
}

std::optional<int> ParseInt(std::wstring_view text)
{
    if (text.empty())
    {
        return std::nullopt;
    }
    // wcstoll 需要以空字符结尾的缓冲区，这里复制一份。
    const std::wstring buffer(text);
    wchar_t* end = nullptr;
    const long long parsed = std::wcstoll(buffer.c_str(), &end, 10);
    if (end == buffer.c_str())
    {
        return std::nullopt;
    }
    // 超出 int 范围的值收到边界，避免窄化后变成相反符号的数。
    return static_cast<int>(std::clamp<long long>(parsed, INT32_MIN, INT32_MAX));
}

std::optional<float> ParseFloat(std::wstring_view text)
{
    if (text.empty())
    {
        return std::nullopt;
    }
    const std::wstring buffer(text);
    wchar_t* end = nullptr;
    const double parsed = std::wcstod(buffer.c_str(), &end);
    if (end == buffer.c_str())
    {
        return std::nullopt;
    }
    return static_cast<float>(parsed);
}

void Settings::Bind(std::wstring_view key, bool& value)
{
    BindCustom(
        key, [&value] { return value ? L"1" : L"0"; },
        [&value](std::wstring_view text)
        {
            // 与 Config::GetBool 认的写法保持一致：1/0 之外也接受 true/false。
            if (text == L"1" || text == L"true" || text == L"True")
            {
                value = true;
            }
            else if (text == L"0" || text == L"false" || text == L"False")
            {
                value = false;
            }
        });
}

void Settings::Bind(std::wstring_view key, int& value, int min, int max)
{
    BindCustom(
        key, [&value, min, max] { return FormatInt(std::clamp(value, min, max)); },
        [&value, min, max](std::wstring_view text)
        {
            if (const std::optional<int> parsed = ParseInt(text))
            {
                value = std::clamp(*parsed, min, max);
            }
        });
}

void Settings::Bind(std::wstring_view key, float& value, float min, float max)
{
    BindCustom(
        key, [&value, min, max] { return FormatFloat(std::clamp(value, min, max)); },
        [&value, min, max](std::wstring_view text)
        {
            const std::optional<float> parsed = ParseFloat(text);
            // NaN 会破坏所有后续比较，按缺省处理。
            if (parsed && *parsed == *parsed)
            {
                value = std::clamp(*parsed, min, max);
            }
        });
}

void Settings::Bind(std::wstring_view key, std::wstring& value)
{
    BindCustom(key, [&value] { return value; },
               [&value](std::wstring_view text) { value = text; });
}

void Settings::BindCustom(std::wstring_view key, Encode encode, Decode decode)
{
    for (Entry& entry : m_entries)
    {
        if (std::wstring_view(entry.key) == key)
        {
            entry.encode = std::move(encode);
            entry.decode = std::move(decode);
            return;
        }
    }
    m_entries.push_back({ std::wstring(key), std::move(encode), std::move(decode) });
}

bool Settings::Load(const std::wstring& path)
{
    m_loaded = false;
    if (!m_config.Load(path))
    {
        SLG_LOG_WARN("settings load failed: {}", core::ToUtf8(path));
        return false;
    }
    m_loaded = true;
    for (const Entry& entry : m_entries)
    {
        // 缺键就保持原值：默认值只在成员初始化里写一次，这里不重复。
        if (m_config.Has(entry.key))
        {
            entry.decode(m_config.Get(entry.key));
        }
    }
    return true;
}

bool Settings::Save()
{
    if (!m_loaded)
    {
        // 没成功读过就没有路径，也无从合并旧键；保持现有文件不动。
        return false;
    }
    for (const Entry& entry : m_entries)
    {
        m_config.Set(entry.key, entry.encode());
    }
    if (!m_config.Save())
    {
        SLG_LOG_WARN("settings save failed: {}", core::ToUtf8(m_config.Path()));
        return false;
    }
    return true;
}

} // namespace core
