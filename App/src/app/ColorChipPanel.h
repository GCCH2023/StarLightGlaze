#pragma once

#include "gfx/Types.h"
#include "ui/Panel.h"
#include "ui/Widgets.h"

namespace app
{

// 前景/背景色块：两块重叠，前景压在背景上、背景只露出右下角，
// 右上角空出来的小方块放交换按钮。面板区域由宿主给出，起点就贴着宿主排布，
// 因此色块会跟着前面的按钮走。
class ColorChipPanel final : public ui::StaticPanel
{
public:
    // 三个控件在宿主分配段内的偏移。顺序即 id 顺序：宿主拿这些常量拼自己的段内 id，
    // 面板不关心用的是哪一段。
    static constexpr ui::WidgetId kPrimarySlot = 0;
    static constexpr ui::WidgetId kSecondarySlot = 1;
    static constexpr ui::WidgetId kSwapSlot = 2;
    static constexpr ui::WidgetId kSlots = 3;

    ColorChipPanel();

    // 段基址由宿主给。kNoWidget 表示尚未分配：此时既不登记命中也不响应交互，
    // 面板仍然会画出来——画的是颜色，不是控件。
    void SetIdBase(ui::WidgetId base) noexcept { m_idBase = base; }
    ui::WidgetId IdBase() const noexcept { return m_idBase; }

    // 三块内容的点按都由点击控件认领，这里只把 id 转告宿主。
    void SetClickCallback(ui::WidgetClick callback, void* context) noexcept
    {
        m_click = callback;
        m_clickContext = context;
    }

    // 两个色块的颜色由宿主每帧推送；面板只负责画，不回读宿主状态。
    // 前景压在背景上、背景只露右下角，这两个概念属于宿主，不属于面板。
    void SetModel(const gfx::Color& primary, const gfx::Color& secondary) noexcept
    {
        m_primary = primary;
        m_secondary = secondary;
    }
    // 当前展示的两个颜色（只读），供用例确认推送确实到达。
    const gfx::Color& Primary() const noexcept { return m_primary; }
    const gfx::Color& Secondary() const noexcept { return m_secondary; }

    ui::PanelFrame Measure(const gfx::Rect& panel, float scale,
                           const ui::Theme& theme) const override;
    void BuildHits(const gfx::Rect& panel, float scale, const ui::Theme& theme,
                   std::vector<ui::PanelHit>& out) const override;
    // 键盘激活：三块内容各自回答是否属于自己。
    bool Activate(ui::WidgetId id) override;
    void Draw(const ui::PanelPaint& paint) const override;

private:
    // 槽位 → 控件 id；未分配基址时一律 kNoWidget，交互状态查不到匹配也就不会亮。
    ui::WidgetId IdAt(ui::WidgetId slot) const noexcept
    {
        return m_idBase == ui::kNoWidget ? ui::kNoWidget : m_idBase + slot;
    }

    ui::WidgetId m_idBase = ui::kNoWidget;
    ui::WidgetClick m_click = nullptr;
    void* m_clickContext = nullptr;
    // 两块色块与右上角的交换按钮：几何每次布局刷新，点击语义留在控件自己身上。
    mutable ui::ClickWidget m_primaryClick;
    mutable ui::ClickWidget m_secondaryClick;
    mutable ui::ClickWidget m_swapClick;
    gfx::Color m_primary{};
    gfx::Color m_secondary{};
};

} // namespace app
