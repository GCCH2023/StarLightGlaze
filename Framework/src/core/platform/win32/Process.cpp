#include "core/Process.h"

#include <Windows.h>

namespace core
{

uint64_t CurrentProcessId()
{
    return static_cast<uint64_t>(GetCurrentProcessId());
}

} // namespace core
