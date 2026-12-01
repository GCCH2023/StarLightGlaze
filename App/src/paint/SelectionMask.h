#pragma once

#include "gfx/Types.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace paint
{

// 选区的新旧结果如何合并：替换、并集、差集。
enum class SelectionCombine
{
    Replace = 0,
    Add,
    Subtract,
};

// 套索路径上的一个采样点，文档像素坐标。
struct SelectionPoint
{
    float x = 0.0f;
    float y = 0.0f;
};

// 轮廓的一段：fixed 是固定的行/列坐标，[start, end) 是沿另一轴的范围。
// 水平段的 fixed 为 y，竖直段的 fixed 为 x。
struct SelectionSpan
{
    int fixed = 0;
    int start = 0;
    int end = 0;
};

// 文档级选区：与画布同尺寸的 8 位覆盖度掩码，0 为未选中，255 为完全选中。
// 画笔、渐变与滤镜按覆盖度调制作用强度，轮廓提取按 128 为阈值。
class SelectionMask final
{
public:
    bool Reset(int width, int height);
    void Clear();
    bool SelectAll();
    bool CopyFrom(const SelectionMask& source);
    bool SameAs(const SelectionMask& other) const;

    int Width() const noexcept { return m_width; }
    int Height() const noexcept { return m_height; }
    bool Empty() const noexcept { return m_empty; }
    const gfx::Rect& Bounds() const noexcept { return m_bounds; }
    const uint8_t* Pixels() const noexcept { return m_pixels.data(); }
    uint8_t* WritablePixels() noexcept { return m_pixels.data(); }

    uint8_t At(int x, int y) const noexcept;
    float CoverageAt(int x, int y) const noexcept;

    // 矩形填充（右下开区间，越界夹取）。value 为 0 时相当于清掉这块。
    void FillRect(int left, int top, int right, int bottom, uint8_t value = 255);
    // 按扫描线填充多边形：每条像素行取 4 条子扫描线，边缘按覆盖度抗锯齿。
    // 结果与已有内容取最大值，便于多次追加。
    void FillPolygon(const SelectionPoint* points, std::size_t count);
    void Invert();
    bool UnionWith(const SelectionMask& source);
    bool Subtract(const SelectionMask& source);
    // 整幅改写 WritablePixels 之后调用，重算空标志与包围盒。
    void RefreshBounds() { UpdateBounds(); }

private:
    void UpdateBounds();

    std::vector<uint8_t> m_pixels;
    int m_width = 0;
    int m_height = 0;
    bool m_empty = true;
    gfx::Rect m_bounds{};
};

// 把掩码转成像素格边：选中像素与未选中像素之间的边界，合并成连续段。
// 绘制层拿它画蚂蚁线，不必每帧扫描整幅掩码。
void BuildSelectionOutline(const SelectionMask& mask, std::vector<SelectionSpan>& horizontal,
                           std::vector<SelectionSpan>& vertical);

} // namespace paint
