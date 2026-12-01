#pragma once

#include "ui/TextField.h"

#include <string>
#include <string_view>

namespace ui
{

// 整数输入：只接受数字，读取时夹取到设定范围，提交时把文本规范化为数值。
// 范围为负时额外接受开头的 '-'（如亮度 -100..100 的对话框）。
class NumberField final
{
public:
    NumberField(int minimum, int maximum);

    void SetRange(int minimum, int maximum);
    int Minimum() const noexcept { return m_minimum; }
    int Maximum() const noexcept { return m_maximum; }
    // 范围包含负数时允许输入负号。
    bool AllowsSign() const noexcept { return m_minimum < 0; }

    void SetValue(int value);
    int Value() const noexcept;
    // 用夹取后的数值重写文本，清掉空串与前导零。
    void Commit();

    bool Insert(wchar_t ch);
    bool Insert(std::wstring_view text);

    TextField& Edit() noexcept { return m_edit; }
    const TextField& Edit() const noexcept { return m_edit; }

private:
    void UpdateMaxLength();

    TextField m_edit;
    int m_minimum = 0;
    int m_maximum = 0;
};

} // namespace ui
