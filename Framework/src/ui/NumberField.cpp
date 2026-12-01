#include "ui/NumberField.h"

#include <algorithm>
#include <cstdlib>

namespace ui
{

NumberField::NumberField(int minimum, int maximum)
{
    SetRange(minimum, maximum);
}

void NumberField::SetRange(int minimum, int maximum)
{
    m_minimum = std::min(minimum, maximum);
    m_maximum = std::max(minimum, maximum);
    UpdateMaxLength();
}

void NumberField::SetValue(int value)
{
    m_edit.SetText(std::to_wstring(std::clamp(value, m_minimum, m_maximum)));
}

int NumberField::Value() const noexcept
{
    long long value = 0;
    bool hasDigit = false;
    bool negative = false;
    for (wchar_t ch : m_edit.Text())
    {
        if (ch == L'-' && !hasDigit)
        {
            negative = true;
            continue;
        }
        if (ch < L'0' || ch > L'9')
        {
            continue;
        }
        hasDigit = true;
        value = value * 10 + (ch - L'0');
        const long long limit = std::max<long long>(m_maximum, -static_cast<long long>(m_minimum));
        if (value > limit)
        {
            // 位数再多也已超出量程，不必继续累计。
            value = limit;
            break;
        }
    }
    if (!hasDigit)
    {
        // 跨零的量程里，空串的语义是"不变"而不是下界：亮度框删空后
        // 提交成 -100 会让用户莫名其妙地得到一张全暗的图。
        return m_minimum < 0 && m_maximum > 0 ? 0 : m_minimum;
    }
    if (negative)
    {
        value = -value;
    }
    if (value > m_maximum)
    {
        return m_maximum;
    }
    if (value < m_minimum)
    {
        return m_minimum;
    }
    return static_cast<int>(value);
}

void NumberField::Commit()
{
    SetValue(Value());
}

bool NumberField::Insert(wchar_t ch)
{
    if (ch == L'-')
    {
        // 负号只能落在最前：已有内容且没有选中时，再按减号不该把文本拼成 "5-"。
        if (!AllowsSign() || (!m_edit.Text().empty() && !m_edit.HasSelection()))
        {
            return false;
        }
        return m_edit.Insert(ch);
    }
    if (ch < L'0' || ch > L'9')
    {
        return false;
    }
    return m_edit.Insert(ch);
}

bool NumberField::Insert(std::wstring_view text)
{
    std::wstring digits;
    digits.reserve(text.size());
    for (wchar_t ch : text)
    {
        if (ch >= L'0' && ch <= L'9')
        {
            digits.push_back(ch);
        }
    }
    if (digits.empty())
    {
        return false;
    }
    // 粘贴同样只认开头的负号；"12-3" 粘进来是 123，不是 -123。
    const size_t first = text.find_first_not_of(L" \t\r\n");
    if (AllowsSign() && first != std::wstring_view::npos && text[first] == L'-')
    {
        digits.insert(digits.begin(), L'-');
    }
    return m_edit.Insert(digits);
}

void NumberField::UpdateMaxLength()
{
    // 位数按量程的绝对值算：-180..180 是 3 位，加上负号可以到 4 个字符。
    const int magnitude = std::max(std::abs(m_minimum), std::abs(m_maximum));
    int digits = 1;
    for (int value = magnitude; value >= 10; value /= 10)
    {
        ++digits;
    }
    m_edit.SetMaxLength(AllowsSign() ? digits + 1 : digits);
}

} // namespace ui
