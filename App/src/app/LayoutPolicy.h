#pragma once

#include "app/AreaKind.h"
#include "ui/LayoutHost.h"

#include <string>

// StarLightGlaze 的布局策略：把区域清单翻译成框架认识的 LayoutPolicy。
namespace app
{

// 区域在菜单、状态栏与拖动标签里的展示名。
std::wstring AreaKindName(ui::AreaKey kind);

// 把 area:: 下的默认布局、尺寸、显隐与滚动规则打包给 ui::LayoutHost。
ui::LayoutPolicy MakeLayoutPolicy();

} // namespace app
