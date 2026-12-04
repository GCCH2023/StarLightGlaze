#include "ui/ListView.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/LayoutMetrics.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>

namespace ui
{

WidgetId ListView::RowWidget(uint32_t id) noexcept
{
    if (id == 0 || id > kMaxRowId)
    {
        return kNoWidget;
    }
    return kRowBase + static_cast<WidgetId>(id);
}

bool ListView::IsRowWidget(WidgetId id) noexcept
{
    return id >= kRowBase && id <= kRowBase + static_cast<WidgetId>(kMaxRowId);
}

uint32_t ListView::RowIdOf(WidgetId id) noexcept
{
    return IsRowWidget(id) ? id - kRowBase : 0;
}

WidgetId ListView::RowToggleWidget(uint32_t id) noexcept
{
    return id != 0 && id <= kMaxRowId ? kRowToggleBase + static_cast<WidgetId>(id) : kNoWidget;
}

WidgetId ListView::RowLockWidget(uint32_t id) noexcept
{
    return id != 0 && id <= kMaxRowId ? kRowLockBase + static_cast<WidgetId>(id) : kNoWidget;
}

bool ListView::IsRowActionWidget(WidgetId id) noexcept
{
    return (id >= kRowToggleBase && id <= kRowToggleBase + kMaxRowId) ||
           (id >= kRowLockBase && id <= kRowLockBase + kMaxRowId);
}

uint32_t ListView::ActionRowId(WidgetId id) noexcept
{
    if (id >= kRowToggleBase && id <= kRowToggleBase + kMaxRowId)
    {
        return id - kRowToggleBase;
    }
    if (id >= kRowLockBase && id <= kRowLockBase + kMaxRowId)
    {
        return id - kRowLockBase;
    }
    return 0;
}

const ListRow* ListView::Row(int index) const noexcept
{
    if (index < 0 || index >= RowCount())
    {
        return nullptr;
    }
    return &m_rows[static_cast<size_t>(index)];
}

ListRow* ListView::MutableRow(int index) noexcept
{
    if (index < 0 || index >= RowCount())
    {
        return nullptr;
    }
    return &m_rows[static_cast<size_t>(index)];
}

ListMetrics ListView::Measure(const gfx::Rect& area, float scale, const Theme& theme) const
{
    ListMetrics out;
    if (area.IsEmpty() || scale <= 0.0f)
    {
        return out;
    }

    const float padding = layout::kSidePadding * scale;
    const float barWidth = theme.scrollbarWidth * scale;
    const float barGap = theme.scrollbarGap * scale;
    const float topGap = 8.0f * scale;

    out.viewport = { area.left + padding, area.top + topGap, area.right - padding - barWidth - barGap,
                     area.bottom - padding };
    if (out.viewport.IsEmpty())
    {
        return {};
    }

    out.track = { area.right - padding - barWidth, out.viewport.top, area.right - padding,
                  out.viewport.bottom };
    // 行高可以被调用方覆盖（紧凑的树形导航）；间距不跟着变，否则紧凑行会粘在一起。
    const float rowHeight = m_rowHeight > 0.0f ? m_rowHeight : layout::kListRow;
    out.rowHeight = rowHeight * scale;
    out.rowPitch = (rowHeight + layout::kListRowGap) * scale;
    out.inset = 8.0f * scale;
    out.indentStep = 16.0f * scale;
    out.arrowWidth = 12.0f * scale;
    out.scale = scale;

    const int count = RowCount();
    if (count > 0)
    {
        out.contentHeight = static_cast<float>(count) * out.rowHeight +
                            static_cast<float>(count - 1) * layout::kListRowGap * scale;
    }

    // 内容一屏放得下时不占滚动条窄列：行高固定，宽度变化不影响总高，直接加宽视口。
    if (out.contentHeight <= out.viewport.Height())
    {
        out.viewport.right = area.right - padding;
        out.track = {};
    }
    return out;
}

gfx::Rect ListView::RowBounds(const ListMetrics& metrics, int index) const
{
    if (index < 0 || index >= RowCount() || metrics.viewport.IsEmpty() ||
        metrics.rowPitch <= 0.0f)
    {
        return {};
    }

    const float top = metrics.viewport.top + static_cast<float>(index) * metrics.rowPitch;
    return { metrics.viewport.left, top, metrics.viewport.right, top + metrics.rowHeight };
}

gfx::Rect ListView::ArrowBounds(const ListMetrics& metrics, int index) const
{
    const ListRow* row = Row(index);
    if (row == nullptr || !row->expandable || metrics.arrowWidth <= 0.0f)
    {
        return {};
    }

    const gfx::Rect bounds = RowBounds(metrics, index);
    if (bounds.IsEmpty())
    {
        return {};
    }

    const float left = bounds.left + metrics.inset +
                       static_cast<float>(row->depth) * metrics.indentStep;
    return { left, bounds.top, left + metrics.arrowWidth, bounds.bottom };
}

gfx::Rect ListView::LockBounds(const ListMetrics& metrics, int index) const
{
    const gfx::Rect row = RowBounds(metrics, index);
    if (row.IsEmpty() || !m_rowActions)
    {
        return {};
    }

    const float scale = metrics.scale;
    const float size = 22.0f * scale;
    const float inset = 2.0f * scale;
    const float top = row.top + (row.Height() - size) * 0.5f;
    return { row.right - inset - size, top, row.right - inset, top + size };
}

gfx::Rect ListView::ToggleBounds(const ListMetrics& metrics, int index) const
{
    const gfx::Rect lock = LockBounds(metrics, index);
    if (lock.IsEmpty())
    {
        return {};
    }

    const float gap = 2.0f * metrics.scale;
    return { lock.left - gap - lock.Width(), lock.top, lock.left - gap, lock.bottom };
}

int ListView::ArrowAt(const ListMetrics& metrics, float x, float y, float scrollOffset) const
{
    const int index = IndexAt(metrics, x, y, scrollOffset);
    const gfx::Rect arrow = ArrowBounds(metrics, index);
    if (arrow.IsEmpty())
    {
        return -1;
    }

    // 箭头只有十几像素宽，命中区左右各放一点，避免必须精确点在符号上。
    const float slop = metrics.arrowWidth * 0.35f;
    if (x < arrow.left - slop || x > arrow.right + slop)
    {
        return -1;
    }
    return index;
}

int ListView::IndexAt(const ListMetrics& metrics, float x, float y, float scrollOffset) const
{
    if (metrics.viewport.IsEmpty() || metrics.rowPitch <= 0.0f)
    {
        return -1;
    }
    // 视口判断用屏幕坐标：内容坐标会随着滚动跑到视口外，拿它卡边界会把
    // 滚进来的行全部判成不命中。
    if (!metrics.viewport.Contains(x, y))
    {
        return -1;
    }

    // 定位行才换成内容坐标。
    const float contentY = y + scrollOffset;
    const int index =
        static_cast<int>(std::floor((contentY - metrics.viewport.top) / metrics.rowPitch));
    if (index < 0 || index >= RowCount())
    {
        return -1;
    }
    // 行与行之间留有间隙，落在缝隙上不命中——与旧的行命中矩形保持一致。
    if (contentY >= metrics.viewport.top + static_cast<float>(index) * metrics.rowPitch +
                        metrics.rowHeight)
    {
        return -1;
    }
    return index;
}

int ListView::IndexOfId(uint32_t id) const
{
    for (int index = 0; index < RowCount(); ++index)
    {
        if (m_rows[static_cast<size_t>(index)].id == id)
        {
            return index;
        }
    }
    return -1;
}

WidgetId ListView::WidgetAt(const ListMetrics& metrics, float x, float y,
                            float scrollOffset) const
{
    const int index = IndexAt(metrics, x, y, scrollOffset);
    const ListRow* row = Row(index);
    if (row == nullptr)
    {
        return kNoWidget;
    }

    // 行内开关优先于整行：点到眼睛/锁时不能同时触发选中。
    gfx::Rect toggle = ToggleBounds(metrics, index);
    gfx::Rect lock = LockBounds(metrics, index);
    toggle.top -= scrollOffset;
    toggle.bottom -= scrollOffset;
    lock.top -= scrollOffset;
    lock.bottom -= scrollOffset;
    if (!toggle.IsEmpty() && toggle.Contains(x, y))
    {
        return RowToggleWidget(row->id);
    }
    if (!lock.IsEmpty() && lock.Contains(x, y))
    {
        return RowLockWidget(row->id);
    }
    return RowWidget(row->id);
}

void ListView::SetDoubleClickWindow(uint32_t windowMs, float spanX, float spanY) noexcept
{
    m_doubleClickTime = windowMs;
    m_doubleClickSpanX = std::max(0.0f, spanX);
    m_doubleClickSpanY = std::max(0.0f, spanY);
}

bool ListView::PointerDown(WidgetId rowWidget, const PointerInput& in, uint32_t messageTime,
                           float thresholdPx)
{
    if (in.action != PointerAction::Down || in.button != PointerButton::Left ||
        !IsRowWidget(rowWidget))
    {
        return false;
    }
    const uint32_t rowId = RowIdOf(rowWidget);
    if (IndexOfId(rowId) < 0)
    {
        return false;
    }
    if (IsPressed())
    {
        CancelInteraction();
    }

    const bool doubleClick = m_hasLastClick && m_lastClickRowId == rowId &&
                             messageTime - m_lastClickTime <= m_doubleClickTime &&
                             std::abs(in.x - m_lastClickPoint.x) <= m_doubleClickSpanX &&
                             std::abs(in.y - m_lastClickPoint.y) <= m_doubleClickSpanY;
    if (doubleClick)
    {
        m_hasLastClick = false;
        if (m_interaction.doubleClicked)
        {
            m_interaction.doubleClicked(rowId);
        }
        if (m_interaction.invalidate)
        {
            m_interaction.invalidate();
        }
        return true;
    }

    m_pressedRowId = rowId;
    m_dropSlot = -1;
    m_drag.Begin(DragKind::ListRow, in.x, in.y, thresholdPx);
    m_lastClickRowId = rowId;
    m_lastClickTime = messageTime;
    m_lastClickPoint = { static_cast<int>(in.x), static_cast<int>(in.y) };
    m_hasLastClick = true;
    m_pointerCaptured = true;
    if (m_interaction.captureChanged)
    {
        m_interaction.captureChanged(true);
    }
    if (m_interaction.invalidate)
    {
        m_interaction.invalidate();
    }
    return true;
}

bool ListView::PointerMove(float x, float y, const ListMetrics& metrics, float scrollOffset)
{
    if (m_pressedRowId == 0)
    {
        return false;
    }
    if (IndexOfId(m_pressedRowId) < 0)
    {
        CancelInteraction();
        return false;
    }

    const bool wasDragging = m_drag.IsDragging();
    m_drag.Update(x, y);
    if (!wasDragging && m_drag.IsDragging())
    {
        m_hasLastClick = false;
        if (m_interaction.dragStarted)
        {
            m_interaction.dragStarted(m_pressedRowId);
        }
    }
    if (!m_drag.IsDragging())
    {
        return false;
    }

    const int slot = SlotAt(y, metrics, scrollOffset);
    if (slot != m_dropSlot)
    {
        m_dropSlot = slot;
        if (m_interaction.invalidate)
        {
            m_interaction.invalidate();
        }
    }
    return true;
}

bool ListView::PointerUp(float, float y, const ListMetrics& metrics, float scrollOffset)
{
    if (m_pressedRowId == 0)
    {
        return false;
    }
    if (IndexOfId(m_pressedRowId) < 0)
    {
        CancelInteraction();
        return false;
    }

    const uint32_t rowId = m_pressedRowId;
    const bool dragged = m_drag.IsDragging();
    const int slot = dragged ? SlotAt(y, metrics, scrollOffset) : -1;
    const bool captured = m_pointerCaptured;
    EndPointerSession();
    if (dragged)
    {
        if (m_interaction.dropped)
        {
            m_interaction.dropped(rowId, slot);
        }
    }
    else if (m_interaction.activated)
    {
        m_interaction.activated(rowId);
    }
    if (captured && m_interaction.captureChanged)
    {
        m_interaction.captureChanged(false);
    }
    if (m_interaction.invalidate)
    {
        m_interaction.invalidate();
    }
    return true;
}

void ListView::CancelInteraction()
{
    const bool hadSession = m_pressedRowId != 0 || m_drag.IsActive() ||
                            m_dropIndicator.IsVisible();
    const bool captured = m_pointerCaptured;
    EndPointerSession();
    m_hasLastClick = false;
    if (captured && m_interaction.captureChanged)
    {
        m_interaction.captureChanged(false);
    }
    if (hadSession && m_interaction.invalidate)
    {
        m_interaction.invalidate();
    }
}

int ListView::SlotAt(float y, const ListMetrics& metrics, float scrollOffset) const noexcept
{
    if (metrics.rowPitch <= 0.0f)
    {
        return 0;
    }
    const float contentY = y + scrollOffset - metrics.viewport.top;
    const int slot = static_cast<int>(std::floor(contentY / metrics.rowPitch + 0.5f));
    return std::clamp(slot, 0, RowCount());
}

void ListView::DrawDropIndicator(gfx::UiRenderer& renderer, const Theme& theme,
                                 const ListMetrics& metrics, float scrollOffset,
                                 float scale) const
{
    if (!m_drag.IsDragging() || m_dropSlot < 0)
    {
        return;
    }
    m_dropIndicator.SetRowSlot(m_dropSlot, metrics.viewport, metrics.rowPitch, scrollOffset,
                               scale);
    m_dropIndicator.Draw(renderer, theme);
}

void ListView::EndPointerSession() noexcept
{
    m_drag.End();
    m_pressedRowId = 0;
    m_dropSlot = -1;
    m_pointerCaptured = false;
    m_dropIndicator.Clear();
}

ListView::RowTextGeometry ListView::TextGeometry(const ListMetrics& metrics, int index,
                                                 float scrollOffset) const
{
    RowTextGeometry out;
    const ListRow* row = Row(index);
    if (row == nullptr)
    {
        return out;
    }
    const gfx::Rect bounds = RowBounds(metrics, index);
    if (bounds.IsEmpty())
    {
        return out;
    }

    const float top = bounds.top - scrollOffset;
    const float bottom = bounds.bottom - scrollOffset;
    // 箭头槽位始终占位：同一层级的行文字才能对齐。
    const float iconLeft = bounds.left + metrics.inset +
                           static_cast<float>(row->depth) * metrics.indentStep +
                           metrics.arrowWidth;
    // 色块 / 文件夹图标占 26 宽 + 10 间距，与 Draw 里的绘制尺寸同源。
    const float labelLeft = iconLeft + (row->swatch || row->folder ? 36.0f * metrics.scale : 0.0f);
    // 横向不滚动，所以行内开关的 x 不受偏移影响，只有 y 要扣。
    // 关掉行内开关时文字区一直铺到内边距：这一支必须和 Draw 走同一个判断，
    // 否则"画到哪"和"量到哪"会分叉，症状是右侧空一截或文字压到图标上。
    const gfx::Rect toggle = ToggleBounds(metrics, index);
    const float labelRight = toggle.IsEmpty()
        ? bounds.right - metrics.inset
        : std::max(labelLeft, toggle.left - 6.0f * metrics.scale);

    out.iconLeft = iconLeft;
    out.labelLeft = labelLeft;
    out.label = { labelLeft, top, labelRight, bottom };
    return out;
}

gfx::Rect ListView::LabelBounds(const ListMetrics& metrics, int index) const
{
    return TextGeometry(metrics, index, 0.0f).label;
}

void ListView::CellBounds(const gfx::Rect& area, float scale, std::vector<gfx::Rect>& out) const
{
    out.clear();
    if (m_columns.empty() || area.IsEmpty() || scale <= 0.0f)
    {
        return;
    }

    // 先量固定列与间距，剩余空间平摊给弹性列。固定列之和超出可用区时弹性列宽度取 0
    // 而不是负数；超出的固定列在下面按右边界夹断。
    float fixed = 0.0f;
    float gaps = 0.0f;
    int flexible = 0;
    for (size_t index = 0; index < m_columns.size(); ++index)
    {
        const ListColumn& column = m_columns[index];
        if (column.width > 0.0f)
        {
            fixed += column.width * scale;
        }
        else
        {
            ++flexible;
        }
        if (index + 1 < m_columns.size())
        {
            gaps += std::max(0.0f, column.gap) * scale;
        }
    }

    const float remaining = area.Width() - fixed - gaps;
    const float flexWidth = flexible > 0 && remaining > 0.0f
        ? remaining / static_cast<float>(flexible)
        : 0.0f;

    out.reserve(m_columns.size());
    float x = area.left;
    for (size_t index = 0; index < m_columns.size(); ++index)
    {
        const ListColumn& column = m_columns[index];
        const float width = column.width > 0.0f ? column.width * scale : flexWidth;
        // 左右边界都夹在可用区内：夹不住的话列会压到行内开关上——裁剪区只在视口一级，
        // 压过去不会被别人挡住，只会和眼睛/锁图标叠在一起；越界的空列也会跑到区域外。
        const float left = std::min(std::max(x, area.left), area.right);
        const float right = std::min(left + std::max(0.0f, width), area.right);
        out.push_back({ left, area.top, std::max(left, right), area.bottom });
        x = right + std::max(0.0f, column.gap) * scale;
    }
}

void ListView::DrawCells(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const Theme& theme,
                         const ListMetrics& metrics, const gfx::Rect& label,
                         const ListRow& row) const
{
    std::vector<gfx::Rect> cells;
    CellBounds(label, metrics.scale, cells);
    const size_t count = std::min(cells.size(), row.cells.size());
    for (size_t index = 0; index < count; ++index)
    {
        const gfx::Rect& bounds = cells[index];
        const ListCell& cell = row.cells[index];
        if (bounds.IsEmpty() || cell.text.empty())
        {
            continue;
        }

        gfx::TextStyle style = m_columns[index].mono ? theme.monoStyle : theme.bodyStyle;
        if (cell.color.a > 0.0f)
        {
            style.color = cell.color;
        }
        if (row.dimmed)
        {
            style.color.a *= 0.55f;
        }

        // 只在真的放不下时开裁剪：换裁剪矩形会断开绘制批次，逐格无脑裁等于白扔性能。
        const bool overflow = text.MeasureWidth(cell.text, style) > bounds.Width() + 0.5f;
        if (overflow)
        {
            renderer.PushClip(bounds);
        }
        switch (m_columns[index].align)
        {
        case ListColumnAlign::Right:
            text.DrawTextRight(renderer, bounds, 0.0f, cell.text, style);
            break;
        case ListColumnAlign::Center:
            text.DrawTextCentered(renderer, bounds, cell.text, style);
            break;
        case ListColumnAlign::Left:
        default:
            text.DrawTextLeft(renderer, bounds, 0.0f, cell.text, style);
            break;
        }
        if (overflow)
        {
            renderer.PopClip();
        }
    }
}

void ListView::Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const Theme& theme,
                    const UiState& state, const ListMetrics& metrics, float scrollOffset,
                    float scale, std::wstring_view emptyText) const
{
    if (metrics.viewport.IsEmpty())
    {
        return;
    }

    if (m_rows.empty())
    {
        if (!emptyText.empty())
        {
            text.DrawTextCentered(renderer, metrics.viewport, emptyText, theme.captionStyle);
        }
        return;
    }

    const gfx::Rect& viewport = metrics.viewport;
    const float radius = theme.cornerRadius * scale;

    renderer.PushClip(viewport);
    for (int index = 0; index < RowCount(); ++index)
    {
        gfx::Rect row = RowBounds(metrics, index);
        row.top -= scrollOffset;
        row.bottom -= scrollOffset;
        if (row.bottom <= viewport.top || row.top >= viewport.bottom)
        {
            continue;
        }

        const ListRow& item = m_rows[static_cast<size_t>(index)];
        const WidgetId id = RowWidget(item.id);
        const bool hot = state.IsHovered(id);
        const bool down = state.IsPressed(id);

        gfx::Color idle = item.selected ? theme.accentSoft : theme.panelRaised;
        if (item.dimmed)
        {
            idle.a *= 0.55f;
        }
        renderer.FillRoundedRect(row, radius, InteractionBackground(state, id, idle, theme));
        if (state.IsFocused(id))
        {
            DrawFocusRing(renderer, row, radius, scale, theme);
        }

        // 层级引导线：每级祖先一条竖线，缩进之外再看得出树的走向。
        if (item.depth > 0)
        {
            gfx::Color guide = theme.border;
            guide.a *= 0.75f;
            const float width = std::max(1.0f, scale);
            for (int level = 1; level <= item.depth; ++level)
            {
                const float x = row.left + metrics.inset +
                                static_cast<float>(level - 1) * metrics.indentStep +
                                metrics.arrowWidth * 0.5f;
                renderer.FillRect({ x, row.top, x + width, row.bottom }, guide);
            }
        }

        // 文字区与图标起点由 TextGeometry 统一给出：LabelBounds 查询走同一份，
        // 两处各算一遍的话，某次改缩进就会"画的在左、量的在右"，而画面看起来仍然正常。
        const RowTextGeometry geometry = TextGeometry(metrics, index, scrollOffset);
        const float iconLeft = geometry.iconLeft;
        const float contentBase = iconLeft - metrics.arrowWidth;
        if (item.expandable)
        {
            const float half = 4.0f * scale;
            const float thickness = std::max(1.0f, 1.2f * scale);
            const float centerX = contentBase + metrics.arrowWidth * 0.5f;
            const float centerY = (row.top + row.bottom) * 0.5f;
            gfx::Color glyph = hot || down ? theme.textPrimary : theme.textSecondary;
            if (item.dimmed)
            {
                glyph.a *= 0.6f;
            }
            renderer.FillRect({ centerX - half, centerY - thickness * 0.5f, centerX + half,
                                centerY + thickness * 0.5f },
                              glyph);
            if (!item.expanded)
            {
                renderer.FillRect({ centerX - thickness * 0.5f, centerY - half,
                                    centerX + thickness * 0.5f, centerY + half },
                                  glyph);
            }
        }
        if (item.swatch)
        {
            const float extent = 26.0f * scale;
            const gfx::Rect box{
                iconLeft,
                row.top + (row.Height() - extent) * 0.5f,
                iconLeft + extent,
                row.top + (row.Height() - extent) * 0.5f + extent,
            };
            if (item.thumbnail != nullptr)
            {
                // 缩略图留了透明边（非正方形画布），棋盘格垫底才看得出哪里是空的。
                DrawCheckerboard(renderer, box, 4.0f * scale);
                const gfx::Color tint{ 1.0f, 1.0f, 1.0f, item.dimmed ? 0.55f : 1.0f };
                renderer.DrawImageQuad(box, { 0.0f, 0.0f, 1.0f, 1.0f }, tint, item.thumbnail);
                renderer.StrokeRoundedRect(box, 2.0f * scale, std::max(1.0f, scale),
                                           theme.border);
            }
            else
            {
                gfx::Color color = item.swatchColor.a > 0.0f
                    ? item.swatchColor
                    : (item.selected ? theme.accent : theme.border);
                if (item.swatchColor.a <= 0.0f && !item.selected && (hot || down))
                {
                    color = theme.textSecondary;
                }
                if (item.dimmed)
                {
                    color.a *= 0.55f;
                }
                renderer.FillRoundedRect(box, 3.0f * scale, color);
            }
        }
        else if (item.folder)
        {
            const float extent = 26.0f * scale;
            const float boxTop = row.top + (row.Height() - extent) * 0.5f;
            const float centerX = iconLeft + extent * 0.5f;
            const float centerY = boxTop + extent * 0.5f;
            gfx::Color glyph = item.selected ? theme.accent : theme.textSecondary;
            if (item.dimmed)
            {
                glyph.a *= 0.6f;
            }
            const float halfW = 8.0f * scale;
            // 书签状凸起 + 主体，和行的色块位置对齐。
            renderer.FillRoundedRect(
                { centerX - halfW, centerY - 8.0f * scale, centerX - halfW * 0.2f,
                  centerY - 2.0f * scale },
                1.0f * scale, glyph);
            renderer.FillRoundedRect(
                { centerX - halfW, centerY - 3.0f * scale, centerX + halfW,
                  centerY + 8.0f * scale },
                2.0f * scale, glyph);
        }

        // 行内开关固定贴右：先摆锁，再摆可见性，文字右侧让出这段空间。
        gfx::Rect toggleRect = ToggleBounds(metrics, index);
        gfx::Rect lockRect = LockBounds(metrics, index);
        toggleRect.top -= scrollOffset;
        toggleRect.bottom -= scrollOffset;
        lockRect.top -= scrollOffset;
        lockRect.bottom -= scrollOffset;

        const gfx::Rect& label = geometry.label;
        if (!m_columns.empty() && !item.cells.empty())
        {
            DrawCells(renderer, text, theme, metrics, label, item);
        }
        else
        {
            gfx::TextStyle labelStyle = theme.bodyStyle;
            gfx::TextStyle trailingStyle = theme.captionStyle;
            if (item.dimmed)
            {
                labelStyle.color.a *= 0.55f;
                trailingStyle.color.a *= 0.55f;
            }
            if (item.trailing.empty())
            {
                text.DrawTextLeft(renderer, label, 0.0f, item.text, labelStyle);
            }
            else
            {
                // 行尾文本固定贴右，名称只用到它左边的空当，放不下就省略，避免两段字叠在一起。
                const float trailingWidth = text.MeasureWidth(item.trailing, trailingStyle);
                const gfx::Rect nameBounds{ label.left, label.top,
                                           std::max(label.left, label.right - trailingWidth -
                                                                    6.0f * scale),
                                           label.bottom };
                text.DrawTextClipped(renderer, nameBounds, 0.0f, item.text, labelStyle);
                text.DrawTextRight(renderer, label, 0.0f, item.trailing, trailingStyle);
            }
        }

        if (!toggleRect.IsEmpty())
        {
            Button toggleButton(RowToggleWidget(item.id), toggleRect);
            toggleButton.SetIcon(item.visible ? ControlIcon::Eye : ControlIcon::EyeOff)
                .SetCompact(true);
            toggleButton.Draw(renderer, text, state, theme, scale);
        }

        if (!lockRect.IsEmpty())
        {
            Button lockButton(RowLockWidget(item.id), lockRect);
            lockButton.SetIcon(item.locked ? ControlIcon::Lock : ControlIcon::LockOpen)
                .SetCompact(true);
            if (item.locked)
            {
                lockButton.SetToggle(true);
            }
            lockButton.Draw(renderer, text, state, theme, scale);
        }
    }
    renderer.PopClip();
}

} // namespace ui
