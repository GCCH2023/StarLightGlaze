#pragma once

#include "core/TaskSystem.h"
#include "paint/BitmapLayer.h"

namespace paint
{

// 图层滤镜：只改当前图层像素，除模糊外 alpha 通道原样保留。
enum class FilterKind
{
    BrightnessContrast = 0,
    HueSaturation,
    Invert,
    GaussianBlur,
};

// 模糊半径上限（像素）。再大也只是把整层抹成一片颜色，同时拖慢确认时的等待。
inline constexpr int kMaxBlurRadius = 100;

struct FilterSettings
{
    FilterKind kind = FilterKind::Invert;
    // -100..100，0 不变。亮度换算成 255 比例的偏移；对比度取经典
    // (259*(c+255))/(255*(259-c)) 公式，端点不会出现除零。
    int brightness = 0;
    int contrast = 0;
    // -180..180 度，循环卷绕；0 不变。
    int hueShift = 0;
    // -100..100：-100 变灰，0 不变，+100 饱和度翻倍。
    int saturation = 0;
    // 高斯模糊半径（像素），0 不模糊；内部按标准差 = 半径/2 做三遍盒式的近似，
    // 边缘向外复制，避免透明边出现暗圈。
    float blurRadius = 0.0f;
};

// 对整层应用滤镜，out 按 source 尺寸重新分配。分配失败返回 false，out 不可用。
bool ApplyFilter(const BitmapLayer& source, const FilterSettings& settings, BitmapLayer& out,
                 const core::CancellationToken& token = {},
                 const core::TaskProgressCallback& progress = {});

} // namespace paint
