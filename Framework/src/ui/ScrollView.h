#pragma once

#include "gfx/Types.h"

namespace ui
{

// 通用竖向滚动模型：保存偏移与视口/滑轨几何，滑块位置按需计算，供任意面板复用。
class ScrollView final
{
public:
    // 面板几何变化后调用；视口与滑轨已排除表头、边距等装饰。
    void Layout(const gfx::Rect& viewport, const gfx::Rect& track, float contentHeight,
                float scale, float minThumbDip);

    float Offset() const noexcept { return m_offset; }
    float MaxOffset() const noexcept { return m_maxOffset; }
    bool IsScrollable() const noexcept { return m_maxOffset > 0.0f; }
    const gfx::Rect& Viewport() const noexcept { return m_viewport; }
    const gfx::Rect& Track() const noexcept { return m_track; }
    gfx::Rect Thumb() const;

    void SetOffset(float offset);
    void ScrollBy(float delta);
    bool Reveal(const gfx::Rect& bounds);

    // 命中滑块时返回 true 并进入拖拽；点在滑轨空白处按一屏跳转并返回 false。
    bool BeginDrag(float x, float y);
    bool IsDragging() const noexcept { return m_dragging; }
    // 指针离开滑轨的容差盒时回退到按下时的偏移；重新进入后恢复跟随。
    void DragTo(float x, float y);
    void EndDrag() noexcept
    {
        m_dragging = false;
        m_dragStartOffset = 0.0f;
    }

private:
    float ThumbHeight() const;

    gfx::Rect m_viewport;
    gfx::Rect m_track;
    float m_contentHeight = 0.0f;
    float m_scale = 1.0f;
    float m_minThumbDip = 28.0f;
    float m_maxOffset = 0.0f;
    float m_offset = 0.0f;
    float m_grab = 0.0f;
    // 拖动起点偏移与"放弃拖拽"的容差带宽度。
    float m_dragStartOffset = 0.0f;
    float m_cancelMargin = 0.0f;
    bool m_dragging = false;
};

} // namespace ui
