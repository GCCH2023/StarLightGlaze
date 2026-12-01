#include "ui/ColorModel.h"

#include <algorithm>
#include <cmath>

namespace ui
{
namespace
{

// RGB 的色相是环形量，1 与 0 是同一种颜色；ColorToHsv 只会返回规范区间 [0,1)。
// 用户把 H 拖到最右端时记忆值保留为 1，这里在从 RGB 反推后把端点还原，
// 否则 360° 会在同一帧里被反算成 0°。
float PreserveHueEndpoint(float remembered, float fromRgb)
{
    constexpr float kEpsilon = 0.0001f;
    return remembered >= 1.0f - kEpsilon && fromRgb <= kEpsilon ? 1.0f : fromRgb;
}

} // namespace

void ColorToHsv(const gfx::Color& color, float* hue, float* saturation, float* value)
{
    const float r = std::clamp(color.r, 0.0f, 1.0f);
    const float g = std::clamp(color.g, 0.0f, 1.0f);
    const float b = std::clamp(color.b, 0.0f, 1.0f);
    const float maximum = std::max({ r, g, b });
    const float minimum = std::min({ r, g, b });
    const float delta = maximum - minimum;
    if (saturation != nullptr)
    {
        *saturation = maximum <= 0.0f ? 0.0f : delta / maximum;
    }
    if (value != nullptr)
    {
        *value = maximum;
    }
    if (hue == nullptr)
    {
        return;
    }
    // 灰阶没有色相：保持调用方填好的值，不要写回 0 把滑轨拽回红色。
    if (delta <= 0.0f)
    {
        return;
    }
    float h = 0.0f;
    if (maximum == r)
    {
        h = std::fmod((g - b) / delta, 6.0f);
    }
    else if (maximum == g)
    {
        h = (b - r) / delta + 2.0f;
    }
    else
    {
        h = (r - g) / delta + 4.0f;
    }
    h /= 6.0f;
    *hue = h < 0.0f ? h + 1.0f : h;
}

ColorHsvState DisplayColorHsv(const gfx::Color& color, float rememberedHue,
                              float rememberedSaturation)
{
    ColorHsvState out;
    const float hue = std::clamp(rememberedHue, 0.0f, 1.0f);
    out.hue = hue;
    ColorToHsv(color, &out.hue, &out.saturation, &out.value);
    out.hue = PreserveHueEndpoint(hue, out.hue);
    // 纯黑在 RGBA 里丢了饱和度（任何饱和度都是黑）：沿用拖拽时记下的那一份，
    // 否则把明度拖到 0 的那一帧，指示点会从右下角瞬间跳到左下角。
    if (out.value <= 0.0001f)
    {
        out.saturation = std::clamp(rememberedSaturation, 0.0f, 1.0f);
    }
    return out;
}

} // namespace ui
