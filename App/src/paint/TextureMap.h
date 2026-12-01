#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace paint
{

// 单通道灰度纹理，取值 [0,1]，用于调制笔刷覆盖度。
// 全部程序化生成，不依赖任何外部图片资源。
struct TextureMap
{
    // 纹理边长（像素），内容为 extent×extent 的紧密排列灰度值。
    int extent = 0;
    std::vector<uint8_t> values;

    bool Empty() const noexcept { return extent <= 0 || values.empty(); }

    // 按环绕方式取一个像素，坐标超出范围自动回绕，便于纸纹无缝平铺。
    float At(int x, int y) const noexcept
    {
        if (Empty())
        {
            return 1.0f;
        }
        x %= extent;
        y %= extent;
        if (x < 0)
        {
            x += extent;
        }
        if (y < 0)
        {
            y += extent;
        }
        return static_cast<float>(values[static_cast<size_t>(y) * static_cast<size_t>(extent) +
                                         static_cast<size_t>(x)]) /
               255.0f;
    }

    // 以归一化坐标双向线性采样并回绕，放大缩小时不会看到马赛克。
    float Sample(float u, float v) const noexcept
    {
        if (Empty())
        {
            return 1.0f;
        }
        const float fx = u * static_cast<float>(extent);
        const float fy = v * static_cast<float>(extent);
        const float floorX = std::floor(fx);
        const float floorY = std::floor(fy);
        const int x0 = static_cast<int>(floorX);
        const int y0 = static_cast<int>(floorY);
        const float tx = fx - floorX;
        const float ty = fy - floorY;
        const float top = At(x0, y0) + (At(x0 + 1, y0) - At(x0, y0)) * tx;
        const float bottom = At(x0, y0 + 1) + (At(x0 + 1, y0 + 1) - At(x0, y0 + 1)) * tx;
        return top + (bottom - top) * ty;
    }
};

// 笔尖纹理：圆形软边为底，叠上沿圆周分布的纤维状起伏。
// 采样时按笔尖局部坐标取，同一笔刷的纹理不会随画布位置游移。
TextureMap MakeBrushTipTexture(int extent, uint32_t seed);

// 纸纹纹理：可无缝平铺的多层值噪声，均值约 0.5。
// 采样时按文档像素坐标取，颗粒固定附着在画布上。
TextureMap MakePaperTexture(int extent, uint32_t seed);

} // namespace paint
