#pragma once

#include <cstdint>

namespace ui
{

// 区域身份。
//
// 框架只把它当不透明键用：查树、比较、跟随拖拽、序列化时原样带过，
// 不解释任何具体值。哪一个整数代表"属性面板"是应用的知识，见 app/AreaKind.h。
// 0 表示"没有身份"——根容器与普通分割容器都用它。
using AreaKey = std::uint32_t;
constexpr AreaKey kNoAreaKey = 0;

} // namespace ui
