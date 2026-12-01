#pragma once

#include "gfx/Types.h"
#include "ui/ColorModel.h"

namespace app
{

struct ToolState;

// 面板显示用的 HSV：色相与饱和度的记忆值来自工具状态，合成规则在
// ui::DisplayColorHsv（端点还原、纯黑保留饱和度）。
ui::ColorHsvState PanelColorHsv(const ToolState& tool);

} // namespace app
