#include "ui/LayoutMetrics.h"

#include <algorithm>

namespace ui::layout
{

HeaderBands HeaderBandsFor(const gfx::Rect& bounds, float scale, float padding)
{
    HeaderBands bands;
    // 先给菜单留出一个按钮的高度，再把剩余高度给第一行；标准高度下正好是 36 + 30。
    const float split = std::clamp(bounds.Height() - kMenuHeight * scale, 0.0f,
                                   kHeaderTitleRow * scale);
    bands.titleRow = { bounds.left, bounds.top, bounds.right, bounds.top + split };
    bands.menuRow = { bounds.left, bands.titleRow.bottom, bounds.right, bounds.bottom };

    const float buttonsLeft = bounds.right - kWindowButton * scale * 3.0f;
    const float textLeft = bounds.left + padding;
    const float textRight = std::max(textLeft, buttonsLeft - kHeaderTitleGap * scale);
    bands.titleText = { textLeft, bands.titleRow.top, textRight, bands.titleRow.bottom };
    return bands;
}

gfx::Rect SliderTrack(const gfx::Rect& row, float scale)
{
    const float inset = 12.0f * scale;
    const float centerY = row.top + 31.0f * scale;
    return { row.left + inset, centerY - 2.0f * scale,
             row.right - inset, centerY + 2.0f * scale };
}

gfx::Rect ComboControl(const gfx::Rect& row, float scale)
{
    const float height = kComboHeight * scale;
    const float top = row.top + (row.Height() - height) * 0.5f;
    return { row.left, top, row.right, top + height };
}

gfx::Rect ColorSwatch(const gfx::Rect& row, float scale)
{
    const float width = kColorSwatchWidth * scale;
    const float height = kColorSwatchHeight * scale;
    const float top = row.top + (row.Height() - height) * 0.5f;
    return { row.right - width, top, row.right, top + height };
}

namespace
{
// 三件套共用的行内垂直居中：高度可能不同，中心线保持一致。
gfx::Rect CenterInRow(const gfx::Rect& row, float left, float width, float height)
{
    const float top = row.top + (row.Height() - height) * 0.5f;
    return { left, top, left + width, top + height };
}
} // namespace

gfx::Rect ColorPrimary(const gfx::Rect& row, float scale)
{
    const float gap = kColorChipGap * scale;
    const float swap = kColorSwapButton * scale;
    const float secondary = kColorSecondaryWidth * scale;
    const float left = row.right - swap - gap - secondary - gap - kColorPrimaryWidth * scale;
    return CenterInRow(row, left, kColorPrimaryWidth * scale, kColorSwatchHeight * scale);
}

gfx::Rect ColorSecondary(const gfx::Rect& row, float scale)
{
    const float gap = kColorChipGap * scale;
    const float swap = kColorSwapButton * scale;
    const float left = row.right - swap - gap - kColorSecondaryWidth * scale;
    return CenterInRow(row, left, kColorSecondaryWidth * scale, kColorSwatchHeight * scale);
}

gfx::Rect ColorSwap(const gfx::Rect& row, float scale)
{
    const float size = kColorSwapButton * scale;
    return CenterInRow(row, row.right - size, size, size);
}

gfx::Rect CheckBox(const gfx::Rect& row, float scale)
{
    const float size = 16.0f * scale;
    const float top = row.top + (row.Height() - size) * 0.5f;
    return { row.left + 2.0f * scale, top, row.left + 2.0f * scale + size, top + size };
}

} // namespace ui::layout
