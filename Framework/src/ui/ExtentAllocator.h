#pragma once

#include <vector>

namespace ui
{

// 把一组浮点长度按整设备像素分配，结果之和精确等于 totalPixels。
// 采用最大余数法：先取下界，再把余下像素依次给小数部分最大的项，
// 小数相同时索引小者优先，保证结果确定。
// 所有权为 0 时退化为等权分配；totalPixels <= 0 时返回全零。
std::vector<int> SnapExtentsToPixels(const std::vector<float>& extents, int totalPixels);

} // namespace ui
