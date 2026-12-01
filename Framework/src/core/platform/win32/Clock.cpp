#include "core/Clock.h"

#include <Windows.h>

namespace core
{

uint64_t SystemTimeTicks()
{
    FILETIME time{};
    GetSystemTimeAsFileTime(&time);
    ULARGE_INTEGER ticks{};
    ticks.LowPart = time.dwLowDateTime;
    ticks.HighPart = time.dwHighDateTime;
    return static_cast<uint64_t>(ticks.QuadPart);
}

} // namespace core
