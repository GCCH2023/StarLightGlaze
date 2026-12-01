#include "app/ColorModel.h"

#include "app/ToolState.h"

#include <algorithm>

namespace app
{

ui::ColorHsvState PanelColorHsv(const ToolState& tool)
{
    return ui::DisplayColorHsv(tool.brushColor, tool.colorHue, tool.colorSaturation);
}

// 颜色来自 RGBA（取色器、色板、吸管、读档、交换）时重算记忆值。纯黑算出
// 饱和度 0 是正确的——此时"用户要的就是黑"，不该保留上一个颜色的鲜艳度。
void ToolState::SyncColorHsvFromRgb()
{
    float hue = colorHue;
    float saturation = 0.0f;
    float value = 0.0f;
    ui::ColorToHsv(brushColor, &hue, &saturation, &value);
    colorHue = std::clamp(hue, 0.0f, 1.0f);
    colorSaturation = saturation;
    colorValue = value;
}

} // namespace app
