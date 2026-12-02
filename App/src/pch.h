#pragma once

// 应用层复用框架的预编译头：两边都会用到的 Windows SDK 与标准库头只维护一份。
// 相对路径是有意的——App 与 Framework 的 include 根都指向各自的 src，
// 写成 "pch.h" 会指向本文件自身。
#include "../Framework/src/pch.h"
