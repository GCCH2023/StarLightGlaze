#include "paint/TextureMap.h"

namespace paint
{
namespace
{
    constexpr float kInvUnit = 1.0f / 4294967295.0f;

    uint32_t Hash(int x, int y, uint32_t seed)
    {
        uint32_t h = seed ^ (static_cast<uint32_t>(x) * 0x9E3779B1u) ^
                     (static_cast<uint32_t>(y) * 0x85EBCA77u);
        h ^= h >> 16;
        h *= 0x7FEB352Du;
        h ^= h >> 15;
        h *= 0x846CA68Bu;
        h ^= h >> 16;
        return h;
    }

    float Lattice(int x, int y, uint32_t seed)
    {
        return static_cast<float>(Hash(x, y, seed)) * kInvUnit;
    }

    int Wrap(int value, int period)
    {
        value %= period;
        return value < 0 ? value + period : value;
    }

    // 周期性值噪声：晶格在 cells 处回绕，左右/上下因此可以无缝拼接。
    float ValueNoise(float u, float v, int cells, uint32_t seed)
    {
        const float fx = u * static_cast<float>(cells);
        const float fy = v * static_cast<float>(cells);
        const float floorX = std::floor(fx);
        const float floorY = std::floor(fy);
        const int x0 = static_cast<int>(floorX);
        const int y0 = static_cast<int>(floorY);
        const float tx = fx - floorX;
        const float ty = fy - floorY;
        // 平滑插值，避免晶格边界出现折线。
        const float sx = tx * tx * (3.0f - 2.0f * tx);
        const float sy = ty * ty * (3.0f - 2.0f * ty);

        const int xa = Wrap(x0, cells);
        const int xb = Wrap(x0 + 1, cells);
        const int ya = Wrap(y0, cells);
        const int yb = Wrap(y0 + 1, cells);
        const float v00 = Lattice(xa, ya, seed);
        const float v10 = Lattice(xb, ya, seed);
        const float v01 = Lattice(xa, yb, seed);
        const float v11 = Lattice(xb, yb, seed);
        const float top = v00 + (v10 - v00) * sx;
        const float bottom = v01 + (v11 - v01) * sx;
        return top + (bottom - top) * sy;
    }

    float Fbm(float u, float v, int baseCells, int octaves, uint32_t seed)
    {
        float sum = 0.0f;
        float amplitude = 1.0f;
        float total = 0.0f;
        int cells = std::max(baseCells, 1);
        for (int octave = 0; octave < octaves; ++octave)
        {
            sum += ValueNoise(u, v, cells, seed + static_cast<uint32_t>(octave) * 1013u) *
                   amplitude;
            total += amplitude;
            amplitude *= 0.5f;
            cells *= 2;
        }
        return total > 0.0f ? sum / total : 0.0f;
    }

    uint8_t ToByte(float value)
    {
        return static_cast<uint8_t>(
            std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    }
}

TextureMap MakeBrushTipTexture(int extent, uint32_t seed)
{
    TextureMap map;
    extent = std::clamp(extent, 8, 1024);
    map.extent = extent;
    map.values.assign(static_cast<size_t>(extent) * static_cast<size_t>(extent), 0);

    const float center = static_cast<float>(extent) * 0.5f;
    const float invCenter = 1.0f / center;
    const float invExtent = 1.0f / static_cast<float>(extent);

    for (int y = 0; y < extent; ++y)
    {
        for (int x = 0; x < extent; ++x)
        {
            const float dx = static_cast<float>(x) + 0.5f - center;
            const float dy = static_cast<float>(y) + 0.5f - center;
            const float radius = std::sqrt(dx * dx + dy * dy) * invCenter;
            if (radius >= 1.0f)
            {
                continue;
            }

            // 圆形软边：内部保持实心，靠外缘渐隐。
            const float edgeT = std::clamp((radius - 0.55f) / 0.45f, 0.0f, 1.0f);
            const float edge = 1.0f - edgeT * edgeT * (3.0f - 2.0f * edgeT);

            // 纤维：绕圆周的一维噪声形成放射状笔毛，再叠细颗粒打破规整。
            const float angle = std::atan2(dy, dx);
            const float around = (angle + 3.14159265f) / (2.0f * 3.14159265f);
            const float bristle = ValueNoise(around, 0.5f, 64, seed);
            const float grain = Fbm(static_cast<float>(x) * invExtent,
                                    static_cast<float>(y) * invExtent, 48, 2, seed ^ 0x5BD1E995u);

            const float shade = 0.55f + 0.35f * bristle + 0.10f * grain;
            map.values[static_cast<size_t>(y) * static_cast<size_t>(extent) +
                       static_cast<size_t>(x)] = ToByte(edge * shade);
        }
    }
    return map;
}

TextureMap MakePaperTexture(int extent, uint32_t seed)
{
    TextureMap map;
    extent = std::clamp(extent, 8, 2048);
    map.extent = extent;
    map.values.assign(static_cast<size_t>(extent) * static_cast<size_t>(extent), 0);

    const float invExtent = 1.0f / static_cast<float>(extent);
    for (int y = 0; y < extent; ++y)
    {
        for (int x = 0; x < extent; ++x)
        {
            // 大尺度起伏给出纸面的疏密，细尺度噪声补上颗粒感。
            const float coarse = Fbm(static_cast<float>(x) * invExtent,
                                     static_cast<float>(y) * invExtent, 16, 4, seed);
            const float fine = Fbm(static_cast<float>(x) * invExtent,
                                   static_cast<float>(y) * invExtent, 128, 2, seed ^ 0x27D4EB2Fu);
            const float value = 0.5f + (coarse - 0.5f) * 1.15f + (fine - 0.5f) * 0.45f;
            map.values[static_cast<size_t>(y) * static_cast<size_t>(extent) +
                       static_cast<size_t>(x)] = ToByte(value);
        }
    }
    return map;
}

} // namespace paint
