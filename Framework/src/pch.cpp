// 只为生成预编译头而存在：MSBuild 用它 /Yc 产出 pch，CMake 走
// target_precompile_headers 时这个文件是一个普通的空编译单元。
#include "pch.h"
