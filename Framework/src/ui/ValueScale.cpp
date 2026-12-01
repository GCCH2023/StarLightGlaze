#include "ui/ValueScale.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace ui
{
namespace
{
    constexpr float kFineStep = 0.005f;
    constexpr float kNormalStep = 0.02f;

    float Clamp01(float value) noexcept
    {
        return std::clamp(value, 0.0f, 1.0f);
    }
}

UnitCurve::UnitCurve(float lowShare) noexcept
    : m_lowShare(std::clamp(lowShare, 0.01f, 0.99f))
{
}

float UnitCurve::ToValue(float position) const noexcept
{
    const float t = Clamp01(position);
    if (t <= 0.5f)
    {
        return 2.0f * t * m_lowShare;
    }
    return m_lowShare + (2.0f * t - 1.0f) * (1.0f - m_lowShare);
}

float UnitCurve::ToPosition(float value) const noexcept
{
    const float v = Clamp01(value);
    const float high = 1.0f - m_lowShare;
    if (v <= m_lowShare)
    {
        return m_lowShare > 0.0f ? v / (2.0f * m_lowShare) : 0.0f;
    }
    return high > 0.0f ? 0.5f + (v - m_lowShare) / (2.0f * high) : 1.0f;
}

float ZoomFromUnit(float position, float minZoom, float maxZoom) noexcept
{
    if (minZoom <= 0.0f || maxZoom <= minZoom)
    {
        return minZoom;
    }
    const double low = static_cast<double>(minZoom);
    const double ratio = static_cast<double>(maxZoom) / low;
    return static_cast<float>(low * std::pow(ratio, static_cast<double>(Clamp01(position))));
}

float ZoomToUnit(float zoom, float minZoom, float maxZoom) noexcept
{
    if (minZoom <= 0.0f || maxZoom <= minZoom)
    {
        return 0.0f;
    }
    const double low = static_cast<double>(minZoom);
    const double high = static_cast<double>(maxZoom);
    const double value = std::clamp(static_cast<double>(zoom), low, high);
    return static_cast<float>(std::log(value / low) / std::log(high / low));
}

std::wstring FormatZoom(float zoom)
{
    const double percent = static_cast<double>(std::max(zoom, 0.0f)) * 100.0;
    if (percent < 10.0)
    {
        return std::format(L"{:.2f}%", percent);
    }
    if (percent < 100.0)
    {
        return std::format(L"{:.1f}%", percent);
    }
    return std::format(L"{:.0f}%", percent);
}

float SliderStep(bool fine) noexcept
{
    return fine ? kFineStep : kNormalStep;
}

} // namespace ui
