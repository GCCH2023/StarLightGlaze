#pragma once

#include <string>
#include <string_view>

namespace core
{

// 项目内部统一使用 UTF-8（std::string）与 UTF-16（std::wstring，Win32 API 边界）。
std::string ToUtf8(std::wstring_view text);
std::wstring ToUtf16(std::string_view text);

} // namespace core
