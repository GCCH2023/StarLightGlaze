#pragma once

#include "gfx/Types.h"

#include <string>
#include <string_view>

namespace app
{

// 配置文件里的颜色文本：#RRGGBBAA，便于用户直接改配置。
// 透明度一并写入，透明背景这类值才能原样往返。
std::wstring FormatColor(const gfx::Color& color);

// 解析失败时返回 false 且不改动 out，调用方据此保留原有默认值。
bool ParseColor(std::wstring_view text, gfx::Color& out);

} // namespace app
