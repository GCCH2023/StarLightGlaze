#pragma once

#include <cstdint>

namespace core
{

// 系统墙钟：100ns 单位（与 FILETIME 同基准），用于恢复包编号等唯一性种子。
uint64_t SystemTimeTicks();

} // namespace core
