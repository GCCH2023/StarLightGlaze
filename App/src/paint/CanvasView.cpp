#include "paint/CanvasView.h"

#include <algorithm>

namespace paint
{
namespace
{
    int NormalizedTurns(int turns)
    {
        return ((turns % 4) + 4) % 4;
    }

    bool SwapsAxes(int turns)
    {
        return (NormalizedTurns(turns) & 1) != 0;
    }

    // 屏幕坐标 y 轴向下，顺时针 90° 为 (x,y) -> (-y,x)。
    void RotateForward(int turns, float& x, float& y)
    {
        switch (NormalizedTurns(turns))
        {
        case 1:
        {
            const float oldX = x;
            x = -y;
            y = oldX;
            break;
        }
        case 2:
            x = -x;
            y = -y;
            break;
        case 3:
        {
            const float oldX = x;
            x = y;
            y = -oldX;
            break;
        }
        default:
            break;
        }
    }

    void RotateBackward(int turns, float& x, float& y)
    {
        RotateForward(4 - NormalizedTurns(turns), x, y);
    }
}

float CanvasView::RotatedWidth(int docWidth, int docHeight) const noexcept
{
    return static_cast<float>(SwapsAxes(quarterTurns) ? docHeight : docWidth);
}

float CanvasView::RotatedHeight(int docWidth, int docHeight) const noexcept
{
    return static_cast<float>(SwapsAxes(quarterTurns) ? docWidth : docHeight);
}

void CanvasView::Fit(const gfx::Rect& viewport, int docWidth, int docHeight, float margin,
                     float minZoom, float maxZoom)
{
    if (docWidth <= 0 || docHeight <= 0 || viewport.IsEmpty())
    {
        return;
    }

    const float availableWidth = std::max(viewport.Width() - margin * 2.0f, 1.0f);
    const float availableHeight = std::max(viewport.Height() - margin * 2.0f, 1.0f);
    const float viewWidth = RotatedWidth(docWidth, docHeight);
    const float viewHeight = RotatedHeight(docWidth, docHeight);
    const float fitZoom = std::min(availableWidth / viewWidth, availableHeight / viewHeight);
    zoom = std::clamp(fitZoom, minZoom, maxZoom);
    offsetX = viewport.left + (viewport.Width() - viewWidth * zoom) * 0.5f;
    offsetY = viewport.top + (viewport.Height() - viewHeight * zoom) * 0.5f;
}

void CanvasView::ClampTo(const gfx::Rect& viewport, int docWidth, int docHeight,
                         float minVisible)
{
    if (!IsReady() || docWidth <= 0 || docHeight <= 0 || viewport.IsEmpty())
    {
        return;
    }

    const float documentWidth = RotatedWidth(docWidth, docHeight) * zoom;
    const float documentHeight = RotatedHeight(docWidth, docHeight) * zoom;
    // 两侧保留量不能超过视口的一半。窄面板里若仍按固定值扣除，可平移区间
    // 会被压到接近 0，甚至反过来触发「无条件居中」，把用户的平移全部抹掉。
    const float keep = std::max(minVisible, 0.0f);
    const float visibleX = std::min(keep, viewport.Width() * 0.5f);
    const float visibleY = std::min(keep, viewport.Height() * 0.5f);

    const float minX = viewport.left - documentWidth + visibleX;
    const float maxX = viewport.right - visibleX;
    // visibleX <= 视口一半时 minX <= maxX 恒成立；兜底分支只防浮点边界。
    offsetX = minX <= maxX ? std::clamp(offsetX, minX, maxX)
                           : viewport.left + (viewport.Width() - documentWidth) * 0.5f;

    const float minY = viewport.top - documentHeight + visibleY;
    const float maxY = viewport.bottom - visibleY;
    offsetY = minY <= maxY ? std::clamp(offsetY, minY, maxY)
                           : viewport.top + (viewport.Height() - documentHeight) * 0.5f;
}

void CanvasView::ZoomAt(float screenX, float screenY, float factor, float minZoom,
                        float maxZoom)
{
    if (!IsReady() || factor <= 0.0f)
    {
        return;
    }

    // offset 直接作用在旋转后的空间里，缩放焦点的推导与未旋转时相同。
    const float documentX = (screenX - offsetX) / zoom;
    const float documentY = (screenY - offsetY) / zoom;

    zoom = std::clamp(zoom * factor, minZoom, maxZoom);
    offsetX = screenX - documentX * zoom;
    offsetY = screenY - documentY * zoom;
}

void CanvasView::DocumentToScreen(float docX, float docY, int docWidth, int docHeight, float& outX,
                                  float& outY) const noexcept
{
    const float halfWidth = static_cast<float>(docWidth) * 0.5f;
    const float halfHeight = static_cast<float>(docHeight) * 0.5f;
    float x = docX - halfWidth;
    float y = docY - halfHeight;
    if (mirrorX)
    {
        x = -x;
    }
    if (mirrorY)
    {
        y = -y;
    }
    RotateForward(quarterTurns, x, y);
    const float rotatedHalfWidth = SwapsAxes(quarterTurns) ? halfHeight : halfWidth;
    const float rotatedHalfHeight = SwapsAxes(quarterTurns) ? halfWidth : halfHeight;
    outX = offsetX + (x + rotatedHalfWidth) * zoom;
    outY = offsetY + (y + rotatedHalfHeight) * zoom;
}

void CanvasView::ScreenToDocument(float screenX, float screenY, int docWidth, int docHeight,
                                  float& outX, float& outY) const noexcept
{
    if (zoom <= 0.0f)
    {
        outX = 0.0f;
        outY = 0.0f;
        return;
    }
    const float halfWidth = static_cast<float>(docWidth) * 0.5f;
    const float halfHeight = static_cast<float>(docHeight) * 0.5f;
    const float rotatedHalfWidth = SwapsAxes(quarterTurns) ? halfHeight : halfWidth;
    const float rotatedHalfHeight = SwapsAxes(quarterTurns) ? halfWidth : halfHeight;
    float x = (screenX - offsetX) / zoom - rotatedHalfWidth;
    float y = (screenY - offsetY) / zoom - rotatedHalfHeight;
    RotateBackward(quarterTurns, x, y);
    if (mirrorX)
    {
        x = -x;
    }
    if (mirrorY)
    {
        y = -y;
    }
    outX = x + halfWidth;
    outY = y + halfHeight;
}

gfx::Rect CanvasView::DocumentBounds(int docWidth, int docHeight) const noexcept
{
    const float width = RotatedWidth(docWidth, docHeight) * zoom;
    const float height = RotatedHeight(docWidth, docHeight) * zoom;
    return { offsetX, offsetY, offsetX + width, offsetY + height };
}

gfx::QuadUv CanvasView::DocumentUv(int docWidth, int docHeight) const noexcept
{
    gfx::QuadUv uv{};
    if (docWidth <= 0 || docHeight <= 0)
    {
        return uv;
    }

    const float halfWidth = static_cast<float>(docWidth) * 0.5f;
    const float halfHeight = static_cast<float>(docHeight) * 0.5f;
    const float viewWidth = RotatedWidth(docWidth, docHeight);
    const float viewHeight = RotatedHeight(docWidth, docHeight);
    const float rotatedHalfWidth = viewWidth * 0.5f;
    const float rotatedHalfHeight = viewHeight * 0.5f;
    // 四边形四角（左上、右上、左下、右下）反算回文档坐标，得到每个角的 UV。
    const float corners[4][2] = {
        { 0.0f, 0.0f },
        { viewWidth, 0.0f },
        { 0.0f, viewHeight },
        { viewWidth, viewHeight },
    };
    for (int i = 0; i < 4; ++i)
    {
        float x = corners[i][0] - rotatedHalfWidth;
        float y = corners[i][1] - rotatedHalfHeight;
        RotateBackward(quarterTurns, x, y);
        if (mirrorX)
        {
            x = -x;
        }
        if (mirrorY)
        {
            y = -y;
        }
        uv.u[i] = (x + halfWidth) / static_cast<float>(docWidth);
        uv.v[i] = (y + halfHeight) / static_cast<float>(docHeight);
    }
    return uv;
}

} // namespace paint
