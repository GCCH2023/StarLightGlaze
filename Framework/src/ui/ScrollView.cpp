#include "ui/ScrollView.h"

#include <algorithm>

namespace ui
{

void ScrollView::Layout(const gfx::Rect& viewport, const gfx::Rect& track, float contentHeight,
                        float scale, float minThumbDip)
{
    m_viewport = viewport;
    m_track = track;
    m_contentHeight = std::max(contentHeight, 0.0f);
    m_scale = scale > 0.0f ? scale : 1.0f;
    m_minThumbDip = minThumbDip;
    m_maxOffset = std::max(m_contentHeight - viewport.Height(), 0.0f);
    m_offset = std::clamp(m_offset, 0.0f, m_maxOffset);
    // 容差带取轨道高的八分之一，且不小于 24 DIP。
    m_cancelMargin = std::max(m_track.Height() * 0.125f, 24.0f * m_scale);
}

float ScrollView::ThumbHeight() const
{
    const float trackHeight = m_track.Height();
    if (m_viewport.IsEmpty() || m_contentHeight <= 0.0f || trackHeight <= 0.0f)
    {
        return 0.0f;
    }
    const float minThumb = std::min(m_minThumbDip * m_scale, trackHeight);
    return std::clamp(trackHeight * m_viewport.Height() / m_contentHeight, minThumb,
                      trackHeight);
}

gfx::Rect ScrollView::Thumb() const
{
    const float height = ThumbHeight();
    if (height <= 0.0f)
    {
        return {};
    }
    const float progress =
        m_maxOffset > 0.0f ? std::clamp(m_offset / m_maxOffset, 0.0f, 1.0f) : 0.0f;
    const float top = m_track.top + (m_track.Height() - height) * progress;
    return { m_track.left, top, m_track.right, top + height };
}

void ScrollView::SetOffset(float offset)
{
    m_offset = std::clamp(offset, 0.0f, m_maxOffset);
}

void ScrollView::ScrollBy(float delta)
{
    SetOffset(m_offset + delta);
}

bool ScrollView::Reveal(const gfx::Rect& bounds)
{
    if (m_viewport.IsEmpty())
    {
        return false;
    }
    const float previous = m_offset;
    if (bounds.top - m_offset < m_viewport.top)
    {
        SetOffset(bounds.top - m_viewport.top);
    }
    else if (bounds.bottom - m_offset > m_viewport.bottom)
    {
        SetOffset(bounds.bottom - m_viewport.bottom);
    }
    return m_offset != previous;
}

bool ScrollView::BeginDrag(float x, float y)
{
    const gfx::Rect thumb = Thumb();
    if (!thumb.IsEmpty() && thumb.Contains(x, y))
    {
        m_dragging = true;
        m_grab = y - thumb.top;
        // 记下按下时的偏移，供"甩出即放弃"回退使用。
        m_dragStartOffset = m_offset;
        return true;
    }

    const float direction = y < thumb.top ? -1.0f : 1.0f;
    ScrollBy(direction * m_viewport.Height());
    return false;
}

void ScrollView::DragTo(float x, float y)
{
    if (!m_dragging)
    {
        return;
    }

    // 指针离开容差盒即视为放弃这次拖动：偏移回到按下时，但保持拖拽与捕获，
    // 重新进入盒内会立刻恢复跟随。
    const gfx::Rect tolerance{
        m_track.left - m_cancelMargin, m_track.top - m_cancelMargin,
        m_track.right + m_cancelMargin, m_track.bottom + m_cancelMargin,
    };
    if (!tolerance.Contains(x, y))
    {
        m_offset = m_dragStartOffset;
        return;
    }

    const float travel = m_track.Height() - ThumbHeight();
    if (travel <= 0.0f || m_maxOffset <= 0.0f)
    {
        return;
    }
    const float progress = std::clamp((y - m_grab - m_track.top) / travel, 0.0f, 1.0f);
    m_offset = progress * m_maxOffset;
}

} // namespace ui
