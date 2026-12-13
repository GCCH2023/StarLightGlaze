#pragma once

// 预编译头：只放"编译昂贵、极少改动、几乎每个编译单元都要用"的第三方头。
//
// 项目自身的头刻意不放进来。它们改动频繁，一旦进入 PCH，改任何一行都会让
// 整份 PCH 与全部编译单元重建，反而拖慢日常增量编译；而 SDK 头这部分是
// 稳定的，每个编译单元省下的解析量可以直接累加。
//
// 图形/字体 API 的头（d3d11.h、dxgi*.h、d3dcompiler.h、dwrite*.h、wrl/client.h）
// 刻意不在这里：它们只在 gfx 实现与确需它们的 .cpp/.h 里显式包含。这样
// ui 与 App 层在编译期就拿不到 D3D/DXGI/DirectWrite 类型，误用会立刻报错，
// 而不是被 PCH 悄悄放行。
//
// UNICODE / _UNICODE / WIN32_LEAN_AND_MEAN / NOMINMAX 由构建脚本统一定义，
// 这里不再重复，Windows.h 的行为与单独包含时保持一致。

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
