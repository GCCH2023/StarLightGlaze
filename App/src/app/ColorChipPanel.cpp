#include "app/ColorChipPanel.h"

#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/Theme.h"

namespace app
{
namespace
{

// 色块与错位量：两块 16 见方错开 10，总占位 26×26，正好放进工具栏。
constexpr float kChipSize = 16.0f;
constexpr float kChipOffset = 10.0f;

struct ChipLayout
{
    // 整个色块簇占用的矩形，供工具栏为按钮预留宽度。
    gfx::Rect content;
    // 前景在左上、背景向右下错开；右上角空地放交换按钮。
    gfx::Rect primary;
    gfx::Rect secondary;
    gfx::Rect swap;
};

ChipLayout MeasureChips(const gfx::Rect& panel, float scale)
{
    ChipLayout out;
    if (panel.IsEmpty())
    {
        return out;
    }
    const float chip = kChipSize * scale;
    const float offset = kChipOffset * scale;
    // 区域由工具栏给出，起点就紧跟在最后一个按钮之后。
    const float left = panel.left;
    const float top = panel.top + (panel.Height() - (chip + offset)) * 0.5f;
    out.primary = { left, top, left + chip, top + chip };
    out.secondary = { left + offset, top + offset, left + offset + chip,
                      top + offset + chip };
    out.swap = { left + chip, top, left + chip + offset, top + offset };
    out.content = { left, top, left + chip + offset, top + chip + offset };
    return out;
}

} // namespace

ColorChipPanel::ColorChipPanel()
{
    // 点击语义归控件：抬手时把"点了哪一块"转告宿主。
    m_primaryClick.SetClick([this]()
    {
        if (m_click != nullptr && IdAt(kPrimarySlot) != ui::kNoWidget)
        {
            m_click(m_clickContext, IdAt(kPrimarySlot));
        }
    });
    m_secondaryClick.SetClick([this]()
    {
        if (m_click != nullptr && IdAt(kSecondarySlot) != ui::kNoWidget)
        {
            m_click(m_clickContext, IdAt(kSecondarySlot));
        }
    });
    m_swapClick.SetClick([this]()
    {
        if (m_click != nullptr && IdAt(kSwapSlot) != ui::kNoWidget)
        {
            m_click(m_clickContext, IdAt(kSwapSlot));
        }
    });
}

ui::PanelFrame ColorChipPanel::Measure(const gfx::Rect& panel, float scale,
                                       const ui::Theme&) const
{
    ui::PanelFrame frame;
    frame.content = MeasureChips(panel, scale).content;
    return frame;
}

void ColorChipPanel::BuildHits(const gfx::Rect& panel, float scale, const ui::Theme&,
                               std::vector<ui::PanelHit>& out) const
{
    const ChipLayout chips = MeasureChips(panel, scale);
    if (chips.content.IsEmpty() || m_idBase == ui::kNoWidget)
    {
        return;
    }
    // 先背景后前景：命中表倒序扫描，重叠带因此归前景。
    m_secondaryClick.SetId(IdAt(kSecondarySlot));
    m_secondaryClick.SetBounds(chips.secondary);
    out.push_back({ chips.secondary, IdAt(kSecondarySlot), &m_secondaryClick });
    m_primaryClick.SetId(IdAt(kPrimarySlot));
    m_primaryClick.SetBounds(chips.primary);
    out.push_back({ chips.primary, IdAt(kPrimarySlot), &m_primaryClick });
    // 交换按钮只有点击：按下归控件，抬手时把 id 转告宿主。
    m_swapClick.SetId(IdAt(kSwapSlot));
    m_swapClick.SetBounds(chips.swap);
    out.push_back({ chips.swap, IdAt(kSwapSlot), &m_swapClick });
}

bool ColorChipPanel::Activate(ui::WidgetId id)
{
    if (m_primaryClick.Id() == id)
    {
        return m_primaryClick.Activate();
    }
    if (m_secondaryClick.Id() == id)
    {
        return m_secondaryClick.Activate();
    }
    return m_swapClick.Id() == id && m_swapClick.Activate();
}

void ColorChipPanel::Draw(const ui::PanelPaint& paint) const
{
    const ChipLayout chips = MeasureChips(paint.panel, paint.scale);
    if (chips.content.IsEmpty())
    {
        return;
    }
    const ui::UiState& state = paint.state;
    const float scale = paint.scale;

    paint.renderer.PushClip(paint.panel);
    // 先画背景，再把前景压上去——重叠本身就是"前景在前"的说明。
    ui::DrawColorChip(paint.renderer, chips.secondary, m_secondary,
                      state.IsHovered(IdAt(kSecondarySlot)), false,
                      state.IsFocused(IdAt(kSecondarySlot)), scale, paint.theme);
    ui::DrawColorChip(paint.renderer, chips.primary, m_primary,
                      state.IsHovered(IdAt(kPrimarySlot)), false,
                      state.IsFocused(IdAt(kPrimarySlot)), scale, paint.theme);
    ui::DrawColorSwapButton(paint.renderer, chips.swap,
                            state.IsHovered(IdAt(kSwapSlot)),
                            state.IsPressed(IdAt(kSwapSlot)),
                            state.IsFocused(IdAt(kSwapSlot)), scale, paint.theme);
    paint.renderer.PopClip();
}

} // namespace app
