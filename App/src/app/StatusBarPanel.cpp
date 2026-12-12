#include "app/StatusBarPanel.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace app
{
namespace
{

constexpr float kCancelWidth = 64.0f;
constexpr float kCancelHeight = 20.0f;

} // namespace

StatusBarPanel::StatusBarPanel()
{
    // 点击语义归控件：这里只在抬手时把"点了取消"转告宿主。
    m_cancel.SetClick([this]()
    {
        if (m_click != nullptr && CancelId() != ui::kNoWidget)
        {
            m_click(m_clickContext, CancelId());
        }
    });
}

ui::PanelFrame StatusBarPanel::Measure(const gfx::Rect& panel, float scale,
                                       const ui::Theme&) const
{
    // 状态栏不要标题栏、不滚动；可点控件单独登记命中。
    (void)panel;
    (void)scale;
    return ui::PanelFrame{};
}

gfx::Rect StatusBarPanel::CancelBounds(const gfx::Rect& panel, float scale,
                                       float padding) const
{
    const float width = kCancelWidth * scale;
    const float height = kCancelHeight * scale;
    const float top = panel.top + (panel.bottom - panel.top - height) * 0.5f;
    return { panel.right - padding - width, top, panel.right - padding, top + height };
}

void StatusBarPanel::BuildHits(const gfx::Rect& panel, float scale, const ui::Theme& theme,
                               std::vector<ui::PanelHit>& out) const
{
    if (CanCancel() && CancelId() != ui::kNoWidget)
    {
        // 取消按钮只有点击：按下归控件，抬手时把 id 转告宿主。
        const gfx::Rect bounds = CancelBounds(panel, scale, theme.padding * scale);
        m_cancel.SetId(CancelId());
        m_cancel.SetBounds(bounds);
        out.push_back({ bounds, CancelId(), &m_cancel });
    }
}

ui::WidgetId StatusBarPanel::HitContent(float x, float y, const ui::UiState& state,
                                        const ui::PanelFrame& frame,
                                        const std::vector<ui::PanelHit>& hits) const
{
    (void)state;
    (void)frame;
    for (auto item = hits.rbegin(); item != hits.rend(); ++item)
    {
        if (item->id != ui::kNoWidget && item->bounds.Contains(x, y))
        {
            return item->id;
        }
    }
    return ui::kNoWidget;
}

void StatusBarPanel::CollectFocus(std::vector<ui::WidgetId>& out,
                                  const std::vector<ui::PanelHit>& hits) const
{
    for (const ui::PanelHit& item : hits)
    {
        if (item.id == CancelId() && item.id != ui::kNoWidget)
        {
            out.push_back(item.id);
            return;
        }
    }
}

bool StatusBarPanel::FindItem(ui::WidgetId id, gfx::Rect* out,
                              const std::vector<ui::PanelHit>& hits) const
{
    for (const ui::PanelHit& item : hits)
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

void StatusBarPanel::Draw(const ui::PanelPaint& paint) const
{
    const StatusBarText& text = m_text;
    const float padding = paint.theme.padding * paint.scale;
    const gfx::TextStyle& style = paint.theme.captionStyle;

    if (HasProgress())
    {
        const gfx::Rect cancel = CancelBounds(paint.panel, paint.scale, padding);
        float progressLeft = paint.panel.left + padding;
        if (!text.left.empty())
        {
            paint.text.DrawTextLeft(paint.renderer, paint.panel, padding, text.left, style);
            progressLeft += paint.text.MeasureWidth(text.left, style) + 16.0f * paint.scale;
        }
        const gfx::Rect progress = { progressLeft, paint.panel.top,
                                     cancel.left - 8.0f * paint.scale, paint.panel.bottom };
        if (progress.right > progress.left)
        {
            const float value = std::clamp(m_progress.value, 0.0f, 1.0f);
            const std::wstring percent =
                std::to_wstring(static_cast<int>(std::lround(value * 100.0f))) + L"%";
            const float valueWidth = paint.text.MeasureWidth(percent, style);
            const gfx::Rect labelBounds = { progress.left, progress.top,
                                            progress.right - valueWidth - 8.0f * paint.scale,
                                            progress.bottom - 4.0f * paint.scale };
            const gfx::Rect valueBounds = { progress.right - valueWidth, progress.top,
                                            progress.right, progress.bottom - 4.0f * paint.scale };
            paint.text.DrawTextClipped(paint.renderer, labelBounds, 0.0f, m_progress.label, style);
            paint.text.DrawTextLeft(paint.renderer, valueBounds, 0.0f, percent, style);
            const gfx::Rect track = { progress.left, progress.bottom - 3.0f * paint.scale,
                                      progress.right, progress.bottom };
            paint.renderer.FillRect(track, paint.theme.track);
            const gfx::Rect fill = { track.left, track.top,
                                     track.left + track.Width() * value, track.bottom };
            if (!fill.IsEmpty())
            {
                paint.renderer.FillRect(fill, paint.theme.accent);
            }
        }
        ui::Button(CancelId(), cancel)
            .SetLabel(m_progress.cancelRequested ? m_cancelPending : m_cancelIdle)
            .SetEnabled(CanCancel())
            .Draw(paint.renderer, paint.text, paint.state, paint.theme, paint.scale);
        return;
    }

    if (!text.left.empty())
    {
        paint.text.DrawTextLeft(paint.renderer, paint.panel, padding, text.left, style);
    }

    // 坐标贴在右段左边，右段本身的位置不随坐标位数变化。
    float rightEdge = paint.panel.right - padding;
    if (!text.right.empty())
    {
        paint.text.DrawTextRight(paint.renderer, paint.panel, padding, text.right, style);
        rightEdge -= paint.text.MeasureWidth(text.right, style);
    }
    if (!text.cursor.empty())
    {
        const std::wstring cursorText = text.cursor + L"  ·  ";
        const float leftLimit =
            paint.panel.left + padding +
            (text.left.empty() ? 0.0f : paint.text.MeasureWidth(text.left, style));
        const float x = rightEdge - paint.text.MeasureWidth(cursorText, style);
        if (x > leftLimit)
        {
            const gfx::Rect anchor{ x, paint.panel.top, paint.panel.right, paint.panel.bottom };
            paint.text.DrawTextLeft(paint.renderer, anchor, 0.0f, cursorText, style);
        }
    }
}

} // namespace app
