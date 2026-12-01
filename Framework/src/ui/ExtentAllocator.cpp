#include "ui/ExtentAllocator.h"

#include <algorithm>
#include <cmath>

namespace ui
{
namespace
{
    struct Fraction
    {
        int index = 0;
        double value = 0.0;
    };
}

std::vector<int> SnapExtentsToPixels(const std::vector<float>& extents, int totalPixels)
{
    std::vector<int> pixels(extents.size(), 0);
    if (extents.empty() || totalPixels <= 0)
    {
        return pixels;
    }

    // 双精度累加配额，避免高 DPI 下多项相加丢失小数部分。
    double weightTotal = 0.0;
    bool hasWeight = false;
    for (float extent : extents)
    {
        const double weight = std::max(static_cast<double>(extent), 0.0);
        weightTotal += weight;
        hasWeight = hasWeight || weight > 0.0;
    }
    if (!hasWeight)
    {
        weightTotal = static_cast<double>(extents.size());
    }

    std::vector<Fraction> fractions;
    fractions.reserve(extents.size());
    int allocated = 0;
    for (size_t i = 0; i < extents.size(); ++i)
    {
        const double weight = hasWeight
            ? std::max(static_cast<double>(extents[static_cast<size_t>(i)]), 0.0)
            : 1.0;
        const double quota = static_cast<double>(totalPixels) * weight / weightTotal;
        const double base = std::floor(quota);
        pixels[i] = static_cast<int>(base);
        allocated += pixels[i];
        fractions.push_back({ static_cast<int>(i), quota - base });
    }

    // 剩余像素数必定落在 [0, 项数) 内；按小数部分降序补齐，平局看索引。
    const int leftover = totalPixels - allocated;
    std::stable_sort(fractions.begin(), fractions.end(),
                     [](const Fraction& a, const Fraction& b) {
                         if (a.value != b.value)
                         {
                             return a.value > b.value;
                         }
                         return a.index < b.index;
                     });
    for (int i = 0; i < leftover && i < static_cast<int>(fractions.size()); ++i)
    {
        ++pixels[static_cast<size_t>(fractions[static_cast<size_t>(i)].index)];
    }
    return pixels;
}

} // namespace ui
