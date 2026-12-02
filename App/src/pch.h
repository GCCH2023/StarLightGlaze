#pragma once

// 应用层复用框架的预编译头：两边都会用到的 Windows SDK 与标准库头只维护一份。
//
// 为什么用相对路径而不是 include 根：MSVC 的引号包含先搜索包含者自身所在目录，
// 写 "pch.h" 会命中本文件（pragma once 直接吃掉，等于空 PCH）；而
// "Framework/src/pch.h" 这类路径又依赖 -I 根，两条构建路径不一致。
// 引号包含相对"包含者所在目录"解析是标准行为，不依赖任何 -I 配置。
// 此处 ../ 到 App，../../ 才到仓库根。
#include "../../Framework/src/pch.h"
