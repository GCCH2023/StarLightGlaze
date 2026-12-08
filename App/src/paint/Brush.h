#pragma once

#include "gfx/Types.h"

#include <algorithm>
#include <cmath>

namespace paint
{

// 软边圆形笔刷参数；半径以文档像素为单位。
//
// 笔压先经曲线整形，再按 influence 线性插值到 [1 - influence, 1]：
// influence 为 0 时该通道完全不看压力，为 1 时零压力缩到最小值。
// 鼠标路径固定按满压送入，因此这里的默认值只影响数位笔。
struct Brush
{
    float radius = 16.0f;
    float hardness = 0.7f;
    // 笔迹间距系数：相邻两个落点的距离 = 系数 × 直径（不含笔压缩小的那一份）。
    // 0.15 是面板「间距」一行的默认值，
    // 喷枪按这套间距连续落点，颜色因此是一层层叠上去的，不是一颗颗撒出来的。
    float spacing = 0.15f;
    float opacity = 1.0f;
    float pressureSize = 0.8f;
    float pressureOpacity = 0.5f;
    float pressureCurve = 1.0f;
    // 纹理强度 [0,1]：0 为纯色圆点，1 为完全按纹理明暗调制。
    // 笔尖纹理按落点局部坐标取样，纸纹按文档像素坐标取样。
    float tipTexture = 0.0f;
    float paperTexture = 0.0f;
    // 混色：画笔色与画布颜色的混合比例 [0,1]。
    // 稀释：降低这一笔的不透明度，模拟颜料被水冲淡。
    // 色延伸：起笔取到的颜色沿笔迹保留的程度 [0,1]，0 表示始终跟随当前位置的颜色。
    float mixing = 0.0f;
    float dilution = 0.0f;
    float colorExtend = 0.0f;
    // 二值笔：落点吸附像素中心，掩码只有"圆内满值、圆外为零"两档。
    // 二值笔不新增管线，只换三个算子——硬掩码、整像素落点、固定间距，
    // 因此这里是一个开关而不是一份独立的笔刷参数。打开时纹理/混色/稀释一律不生效
    // （面板里本来也不给这几行），边缘的对角台阶是预期效果；落笔直接把像素写成
    // 前景色，不做 alpha 合成，也不随笔压改变大小或不透明度。
    bool binary = false;
    gfx::Color color{ 0.09f, 0.10f, 0.12f, 1.0f };

    // 归一化压力经幂曲线整形后的系数 [0,1]。
    float PressureFactor(float pressure) const noexcept
    {
        const float clamped = std::clamp(pressure, 0.0f, 1.0f);
        const float curve = std::max(pressureCurve, 0.05f);
        return curve == 1.0f ? clamped : std::pow(clamped, curve);
    }

    float RadiusAt(float pressure) const noexcept
    {
        return std::max(radius * Response(pressure, pressureSize), 0.5f);
    }

    // 只含笔压影响，颜色自身的 alpha 由调用方再乘。
    float OpacityAt(float pressure) const noexcept
    {
        return opacity * Response(pressure, pressureOpacity);
    }

private:
    float Response(float pressure, float influence) const noexcept
    {
        const float factor = PressureFactor(pressure);
        return 1.0f + (factor - 1.0f) * std::clamp(influence, 0.0f, 1.0f);
    }
};

// 一笔内携带的画布取色。起笔时取一次，之后按色延伸向当前位置的颜色靠拢，
// 收笔后丢弃；放在笔画状态里而不是 Brush 上，避免两支笔画共享。
struct PickupColor
{
    gfx::Color color{};
    bool valid = false;
};

} // namespace paint
