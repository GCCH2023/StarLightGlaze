#pragma once

#include <cstdint>

namespace core
{

// 当前进程号：让不同进程产生的恢复包编号不撞车。
uint64_t CurrentProcessId();

} // namespace core
