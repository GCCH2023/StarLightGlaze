#pragma once

#include <cstddef>
#include <cstdint>

namespace paint
{

// 图层混合模式。只收录可分量计算的模式（亮度/色相这类不可分量模式另行处理）。
// 名称由应用层提供，内核只认枚举。
enum class BlendMode : int
{
    Normal = 0,
    Multiply,
    Screen,
    Overlay,
    SoftLight,
    HardLight,
    Darken,
    Lighten,
    ColorDodge,
    ColorBurn,
    LinearDodge,
    LinearBurn,
    VividLight,
    LinearLight,
    PinLight,
    HardMix,
    Difference,
    Exclusion,
    Subtract,
    Divide,
    Count
};

inline constexpr int kBlendModeCount = static_cast<int>(BlendMode::Count);

// 单通道混合函数：backdrop/source 为 [0,1] 直通颜色，返回 [0,1]。
// 公式对齐常见图像合成规范，不涉及 alpha；alpha 由合成阶段处理。
float BlendChannel(BlendMode mode, float backdrop, float source) noexcept;

// 把一个像素按 mode 与 opacity 合成到 dst 上（src/dst 均为直通 alpha RGBA8）。
// opacity 是图层不透明度，乘在源 alpha 上。
void BlendPixel(uint8_t* dst, const uint8_t* src, BlendMode mode, float opacity) noexcept;

// 按行批量合成 count 个像素；内部先按不透明度折算 alpha，再用直通 alpha 的
// source-over 公式与混合函数组合。opacity 为 1 且 Normal 时等价于普通叠加。
void BlendRow(uint8_t* dst, const uint8_t* src, std::size_t count, BlendMode mode,
              float opacity) noexcept;

} // namespace paint
