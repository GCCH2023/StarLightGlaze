#include "ui/Panel.h"

#include "gfx/UiRenderer.h"
#include "ui/Area.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/LayoutMetrics.h"
#include "ui/ScrollView.h"
#include "ui/Theme.h"

namespace ui
{

gfx::Rect TitleRect(const gfx::Rect& panel, float scale)
{
    return { panel.left, panel.top, panel.right, panel.top + layout::kSideTitle * scale };
}

WidgetId PanelWidget::HitContent(float x, float y, const UiState& state, const PanelFrame& frame,
                                  const std::vector<PanelHit>& hits) const
{
    if (frame.content.IsEmpty())
    {
        return kNoWidget;
    }
    // 滚动条轨道由区域在进入内容之前认领。
    if (!frame.content.Contains(x, y))
    {
        return kNoWidget;
    }
    // 命中项登记的是未滚动坐标，查找时补上当前偏移。
    const float offset = ScrollOffset(state);
    for (auto item = hits.rbegin(); item != hits.rend(); ++item)
    {
        if (HitTestItem(*item, x, y + offset, state))
        {
            return item->id;
        }
    }
    return kNoWidget;
}

void PanelWidget::CollectFocus(std::vector<WidgetId>& out,
                                const std::vector<PanelHit>& hits) const
{
    for (const PanelHit& item : hits)
    {
        if (item.id != kNoWidget)
        {
            out.push_back(item.id);
        }
    }
}

bool PanelWidget::FindItem(WidgetId id, gfx::Rect* out,
                            const std::vector<PanelHit>& hits) const
{
    for (const PanelHit& item : hits)
    {
        if (item.id == id)
        {
            if (out != nullptr)
            {
                *out = item.bounds;
            }
            return true;
        }
    }
    return false;
}

bool PanelWidget::RevealFocus(WidgetId id, const std::vector<PanelHit>& hits)
{
    return FindItem(id, nullptr, hits);
}

bool PanelInputSession::MakeInput(const Area& area, const UiState& state, bool shift, float x,
                                  float y, PointerInput& out) const
{
    const PanelWidget* panel = area.Panel();
    if (panel == nullptr)
    {
        return false;
    }
    out.x = x;
    out.y = y + panel->ScrollOffset(state);
    out.shift = shift;
    return true;
}

bool PanelInputSession::Begin(const std::vector<Area*>& areas, const UiState& state, bool shift,
                              float x, float y)
{
    for (Area* area : areas)
    {
        if (area == nullptr || !area->PanelContains(x, y))
        {
            continue;
        }
        PanelWidget* panel = area->EditablePanel();
        PointerInput in;
        if (panel == nullptr || !MakeInput(*area, state, shift, x, y, in))
        {
            return false;
        }
        in.action = PointerAction::Down;
        in.button = PointerButton::Left;
        // 命中项登记了控件本体时，按下直接投给控件：谁命中谁处理。
        // 面板只在没有控件认领时兜底（纯几何的静态命中项走这条路）。
        if (Widget* widget = area->HitWidget(x, y, state))
        {
            if (widget->OnPointerDown(in))
            {
                m_area = area;
                m_panel = panel;
                m_widget = widget;
                return true;
            }
        }
        if (!panel->OnPointerDown(in))
        {
            return false;
        }
        m_area = area;
        m_panel = panel;
        return true;
    }
    return false;
}

bool PanelInputSession::Move(const UiState& state, bool shift, float x, float y)
{
    if (m_panel == nullptr || m_area == nullptr)
    {
        return false;
    }
    PointerInput in;
    if (!MakeInput(*m_area, state, shift, x, y, in))
    {
        Cancel();
        return false;
    }
    in.action = PointerAction::Move;
    in.button = PointerButton::Left;
    if (m_widget != nullptr)
    {
        // 认领了按下的控件独占移动，面板收不到。
        m_widget->OnPointerMove(in);
        return true;
    }
    return m_panel->OnPointerMove(in);
}

void PanelInputSession::End(const UiState& state, bool shift, float x, float y)
{
    Area* area = m_area;
    PanelWidget* panel = m_panel;
    Widget* widget = m_widget;
    m_area = nullptr;
    m_panel = nullptr;
    m_widget = nullptr;
    if (panel == nullptr || area == nullptr)
    {
        return;
    }
    PointerInput in;
    if (!MakeInput(*area, state, shift, x, y, in))
    {
        if (widget != nullptr)
        {
            widget->OnPointerCancel();
        }
        else
        {
            panel->OnPointerCancel();
        }
        return;
    }
    in.action = PointerAction::Up;
    in.button = PointerButton::Left;
    if (widget != nullptr)
    {
        widget->OnPointerUp(in);
        return;
    }
    panel->OnPointerUp(in);
}

void PanelInputSession::Cancel() noexcept
{
    PanelWidget* panel = m_panel;
    Widget* widget = m_widget;
    m_area = nullptr;
    m_panel = nullptr;
    m_widget = nullptr;
    if (widget != nullptr)
    {
        widget->OnPointerCancel();
        return;
    }
    if (panel != nullptr)
    {
        panel->OnPointerCancel();
    }
}

void ScrollablePanel::LayoutScroll(const gfx::Rect& panel, float scale, const Theme& theme)
{
    const PanelFrame frame = Measure(panel, scale, theme);
    m_scroll.Layout(frame.content, frame.track, frame.contentHeight, scale,
                    theme.scrollbarMinThumb);
}

bool ScrollablePanel::IsScrollable(const UiState&) const
{
    return m_scroll.IsScrollable();
}

float ScrollablePanel::ScrollOffset(const UiState&) const
{
    return m_scroll.Offset();
}

bool ScrollablePanel::RevealFocus(WidgetId id, const std::vector<PanelHit>& hits)
{
    gfx::Rect bounds;
    if (!FindItem(id, &bounds, hits))
    {
        return false;
    }
    // 视口上方的命中项属于固定标题栏，不随内容滚动。
    if (bounds.bottom <= m_scroll.Viewport().top)
    {
        return true;
    }
    m_scroll.Reveal(bounds);
    return true;
}

PanelFrame ScrollablePanel::MakeFrame(const gfx::Rect& header, const gfx::Rect& content,
                                      const gfx::Rect& track, float contentHeight) const
{
    PanelFrame frame;
    frame.header = header;
    frame.content = content;
    frame.track = track;
    frame.contentHeight = contentHeight;
    frame.scrollId = m_scrollId;
    return frame;
}

void ScrollablePanel::DrawScrollbar(gfx::UiRenderer& renderer, const UiState& state,
                                    const Theme& theme) const
{
    if (m_scrollId == kNoWidget)
    {
        return;
    }
    ui::DrawScrollbar(renderer, m_scroll, state.IsHovered(m_scrollId),
                      state.IsPressed(m_scrollId), theme);
}

} // namespace ui
