#pragma once

#include "gfx/Types.h"

namespace ui
{

// 用户色板容量：超出后最早的色块被挤掉。颜色面板与宿主状态共用这一个数字。
inline constexpr int kPaletteCapacity = 24;

// 颜色 → HSV。饱和度或明度为 0 时色相没有意义，保持 *hue 原值（调用方先填记忆值）。
// 面板画滑轨、宿主解算拖动与回写都走这一份，各写一遍迟早会在边界上对不齐。
void ColorToHsv(const gfx::Color& color, float* hue, float* saturation, float* value);

// 面板显示用的 HSV。RGBA 存不下全部信息：纯黑丢了饱和度、灰/黑丢了色相，
// 所以这两个分量要由调用方给出记忆值，否则把明度拖到 0 时指示点会瞬间跳变。
struct ColorHsvState
{
    float hue = 0.0f;
    float saturation = 0.0f;
    float value = 0.0f;
};

// 合成显示用 HSV：色相取记忆值（RGB 反推的端点要还原），纯黑时饱和度也取记忆值。
// 这两个例外是「面板看起来不跳」的全部理由，与业务无关，所以留在框架里。
ColorHsvState DisplayColorHsv(const gfx::Color& color, float rememberedHue,
                              float rememberedSaturation);

} // namespace ui
