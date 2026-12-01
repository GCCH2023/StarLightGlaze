#include "paint/Blend.h"

#include <algorithm>
#include <cmath>

namespace paint
{
namespace
{

float HardLightChannel(float cb, float cs) noexcept
{
    return cs <= 0.5f ? 2.0f * cs * cb : 1.0f - 2.0f * (1.0f - cs) * (1.0f - cb);
}

float ColorDodgeChannel(float cb, float cs) noexcept
{
    if (cb <= 0.0f)
    {
        return 0.0f;
    }
    if (cs >= 1.0f)
    {
        return 1.0f;
    }
    return std::min(1.0f, cb / (1.0f - cs));
}

float ColorBurnChannel(float cb, float cs) noexcept
{
    if (cb >= 1.0f)
    {
        return 1.0f;
    }
    if (cs <= 0.0f)
    {
        return 0.0f;
    }
    return 1.0f - std::min(1.0f, (1.0f - cb) / cs);
}

float SoftLightChannel(float cb, float cs) noexcept
{
    if (cs <= 0.5f)
    {
        return cb - (1.0f - 2.0f * cs) * cb * (1.0f - cb);
    }
    const float curve = cb <= 0.25f ? ((16.0f * cb - 12.0f) * cb + 4.0f) * cb : std::sqrt(cb);
    return cb + (2.0f * cs - 1.0f) * (curve - cb);
}

float VividLightChannel(float cb, float cs) noexcept
{
    return cs <= 0.5f ? ColorBurnChannel(cb, 2.0f * cs)
                      : ColorDodgeChannel(cb, 2.0f * cs - 1.0f);
}

uint8_t ToByte(float value) noexcept
{
    return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

} // namespace

float BlendChannel(BlendMode mode, float backdrop, float source) noexcept
{
    const float cb = std::clamp(backdrop, 0.0f, 1.0f);
    const float cs = std::clamp(source, 0.0f, 1.0f);
    switch (mode)
    {
    case BlendMode::Multiply:
        return cb * cs;
    case BlendMode::Screen:
        return cb + cs - cb * cs;
    case BlendMode::Overlay:
        return HardLightChannel(cs, cb);
    case BlendMode::SoftLight:
        return SoftLightChannel(cb, cs);
    case BlendMode::HardLight:
        return HardLightChannel(cb, cs);
    case BlendMode::Darken:
        return std::min(cb, cs);
    case BlendMode::Lighten:
        return std::max(cb, cs);
    case BlendMode::ColorDodge:
        return ColorDodgeChannel(cb, cs);
    case BlendMode::ColorBurn:
        return ColorBurnChannel(cb, cs);
    case BlendMode::LinearDodge:
        return std::min(1.0f, cb + cs);
    case BlendMode::LinearBurn:
        return std::max(0.0f, cb + cs - 1.0f);
    case BlendMode::VividLight:
        return VividLightChannel(cb, cs);
    case BlendMode::LinearLight:
        return cs <= 0.5f ? std::max(0.0f, cb + 2.0f * cs - 1.0f)
                          : std::min(1.0f, cb + 2.0f * cs - 1.0f);
    case BlendMode::PinLight:
        return cs <= 0.5f ? std::min(cb, 2.0f * cs) : std::max(cb, 2.0f * cs - 1.0f);
    case BlendMode::HardMix:
        return VividLightChannel(cb, cs) < 0.5f ? 0.0f : 1.0f;
    case BlendMode::Difference:
        return std::abs(cb - cs);
    case BlendMode::Exclusion:
        return cb + cs - 2.0f * cb * cs;
    case BlendMode::Subtract:
        return std::max(0.0f, cb - cs);
    case BlendMode::Divide:
        return cs <= 0.0f ? 1.0f : std::min(1.0f, cb / cs);
    case BlendMode::Normal:
    case BlendMode::Count:
    default:
        return cs;
    }
}

void BlendRow(uint8_t* dst, const uint8_t* src, std::size_t count, BlendMode mode,
              float opacity) noexcept
{
    if (dst == nullptr || src == nullptr || count == 0)
    {
        return;
    }
    const float layerOpacity = std::clamp(opacity, 0.0f, 1.0f);
    if (layerOpacity <= 0.0f)
    {
        return;
    }
    for (std::size_t index = 0; index < count; ++index, dst += 4, src += 4)
    {
        const float sourceAlpha = static_cast<float>(src[3]) / 255.0f * layerOpacity;
        if (sourceAlpha <= 0.0f)
        {
            continue;
        }
        const float backdropAlpha = static_cast<float>(dst[3]) / 255.0f;
        const float outAlpha = sourceAlpha + backdropAlpha * (1.0f - sourceAlpha);
        if (outAlpha <= 0.0f)
        {
            continue;
        }
        for (int channel = 0; channel < 3; ++channel)
        {
            const float cb = static_cast<float>(dst[channel]) / 255.0f;
            const float cs = static_cast<float>(src[channel]) / 255.0f;
            // 只在有底色的地方走混合函数，其余按普通 source-over 补源色。
            const float blended = BlendChannel(mode, cb, cs);
            const float premultiplied =
                sourceAlpha * ((1.0f - backdropAlpha) * cs + backdropAlpha * blended) +
                (1.0f - sourceAlpha) * backdropAlpha * cb;
            dst[channel] = ToByte(premultiplied / outAlpha);
        }
        dst[3] = ToByte(outAlpha);
    }
}

void BlendPixel(uint8_t* dst, const uint8_t* src, BlendMode mode, float opacity) noexcept
{
    BlendRow(dst, src, 1, mode, opacity);
}

} // namespace paint
