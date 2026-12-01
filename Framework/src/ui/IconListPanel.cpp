#include "ui/IconListPanel.h"

#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/LayoutMetrics.h"
#include "ui/Panel.h"
#include "ui/Theme.h"
#include "ui/Glyphs.h"

#include <algorithm>

namespace ui
{

IconGrid PlanIconGrid(const gfx::Rect& panel, float scale, float padding, int count)
{
    IconGrid grid;
    if (count <= 0 || panel.IsEmpty())
    {
        return grid;
    }

    float size = ui::layout::kToolButton * scale;
    const float gap = ui::layout::kToolGap * scale;
    const float pad = padding * scale;
    const float available = std::max(0.0f, panel.Width() - pad * 2.0f);

    // 列数只看宽度：窄到连一格都放不下时仍留一列，按钮居中挤着也比不画好。
    // 上限收到工具个数，避免工具很少时列数算得比实际按钮还多。
    int columns = static_cast<int>((available + gap) / (size + gap));
    columns = std::clamp(columns, 1, count);
    const int rows = (count + columns - 1) / columns;

    // 高度不够时先压缩按钮而不是直接丢掉末尾的工具：工具增加后，
    // 窄窗口里的最后一个工具也应当看得见、点得到。
    const float availableHeight = panel.Height() - pad * 2.0f;
    const float fitSize = (availableHeight - static_cast<float>(rows - 1) * gap) /
                          static_cast<float>(rows);
    if (fitSize > 0.0f && size > fitSize)
    {
        size = std::max(fitSize, 22.0f * scale);
    }
    const float pitch = size + gap;
    const float gridWidth = columns * size + static_cast<float>(columns - 1) * gap;
    // 面板比网格还窄时贴左边：宁可吃掉一点内边距，也不能让按钮跑到面板外面。
    const float left = std::max(panel.left + (panel.Width() - gridWidth) * 0.5f, panel.left);
    const float limit = panel.bottom - pad;

    for (int index = 0; index < count; ++index)
    {
        const int column = index % columns;
        const int row = index / columns;
        const float x = left + static_cast<float>(column) * pitch;
        const float y = panel.top + pad + static_cast<float>(row) * pitch;
        // 高度放不下的按钮直接不登记：画不出来也就不该点得到。
        if (y + size > limit)
        {
            break;
        }
        grid.buttons.push_back({ x, y, x + size, y + size });
    }

    grid.columns = columns;
    grid.rows = (static_cast<int>(grid.buttons.size()) + columns - 1) / columns;
    return grid;
}

PanelFrame IconListPanel::Measure(const gfx::Rect& panel, float scale,
                                  const Theme&) const
{
    // 工具列不滚动、不要标题栏；整块面板就是内容区，按钮在内容区内排成网格。
    (void)scale;
    PanelFrame frame;
    frame.content = panel;
    return frame;
}

void IconListPanel::BuildHits(const gfx::Rect& panel, float scale, const Theme& theme,
                              std::vector<PanelHit>& out) const
{
    const IconGrid grid =
        PlanIconGrid(panel, scale, theme.padding, static_cast<int>(m_titles.size()));
    if (m_idBase == kNoWidget)
    {
        return;
    }
    for (size_t index = 0; index < grid.buttons.size(); ++index)
    {
        out.push_back({ grid.buttons[index], m_idBase + static_cast<WidgetId>(index) });
    }
}

void IconListPanel::Draw(const PanelPaint& paint) const
{
    const UiState& state = paint.state;
    const int active = m_active;

    const float hairline = std::max(paint.scale, 1.0f);
    const float radius = paint.theme.cornerRadius * paint.scale;

    for (const PanelHit& item : paint.hits)
    {
        const int index = static_cast<int>(item.id - m_idBase);
        const bool selected = index == active;
        const bool hot = state.IsHovered(item.id);
        const bool down = state.IsPressed(item.id);
        // 只给条目序号找图形；宿主没给到这个序号就只画底板，不留占位符号。
        const bool hasGlyph = index >= 0 && index < static_cast<int>(m_icons.size());

        const gfx::Color fill = InteractionBackground(
            state, item.id, selected ? paint.theme.accentSoft : paint.theme.panelRaised,
            paint.theme);
        paint.renderer.FillRoundedRect(item.bounds, radius, fill);
        if (selected || down)
        {
            paint.renderer.StrokeRoundedRect(item.bounds, radius, hairline, paint.theme.accent);
        }
        if (state.IsFocused(item.id))
        {
            DrawFocusRing(paint.renderer, item.bounds, radius, paint.scale, paint.theme);
        }
        if (!hasGlyph)
        {
            continue;
        }

        const float iconSize = 20.0f * paint.scale;
        const gfx::Rect icon{
            item.bounds.left + (item.bounds.Width() - iconSize) * 0.5f,
            item.bounds.top + (item.bounds.Height() - iconSize) * 0.5f,
            item.bounds.left + (item.bounds.Width() + iconSize) * 0.5f,
            item.bounds.top + (item.bounds.Height() + iconSize) * 0.5f,
        };
        gfx::Color iconColor = paint.theme.textSecondary;
        if (selected)
        {
            iconColor = paint.theme.accent;
        }
        else if (hot || down)
        {
            iconColor = paint.theme.textPrimary;
        }
        DrawGlyph(paint.renderer, icon, m_icons[static_cast<size_t>(index)], paint.scale,
                     iconColor);
    }
}

} // namespace ui
