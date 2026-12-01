#pragma once

#include "gfx/Types.h"

namespace paint
{

// 文档坐标（像素）到屏幕坐标（物理像素）的视图变换。
// 画布可按 90° 的整数倍旋转、沿文档自身中轴镜像；旋转在文档坐标系里绕中心进行，
// 变换后的文档仍是一个轴对齐矩形，网格与裁切都不需要额外的几何支持。
struct CanvasView
{
    float zoom = 0.0f;      // 屏幕像素 / 文档像素；0 表示尚未初始化
    float offsetX = 0.0f;   // 旋转后文档原点在屏幕上的位置
    float offsetY = 0.0f;
    // 顺时针 90° 的次数，取值 0–3；镜像先于旋转作用在文档坐标上。
    int quarterTurns = 0;
    bool mirrorX = false;   // 沿文档竖直中线左右镜像
    bool mirrorY = false;   // 沿文档水平中线上下镜像

    bool IsReady() const noexcept { return zoom > 0.0f; }

    // 旋转后文档在视图单位下的宽高（未乘 zoom）：奇数个 90° 时宽高互换。
    float RotatedWidth(int docWidth, int docHeight) const noexcept;
    float RotatedHeight(int docWidth, int docHeight) const noexcept;

    void Fit(const gfx::Rect& viewport, int docWidth, int docHeight, float margin,
             float minZoom, float maxZoom);
    void ClampTo(const gfx::Rect& viewport, int docWidth, int docHeight, float minVisible);
    void ZoomAt(float screenX, float screenY, float factor, float minZoom, float maxZoom);
    void Pan(float dx, float dy) noexcept
    {
        offsetX += dx;
        offsetY += dy;
    }

    void DocumentToScreen(float docX, float docY, int docWidth, int docHeight, float& outX,
                          float& outY) const noexcept;
    void ScreenToDocument(float screenX, float screenY, int docWidth, int docHeight, float& outX,
                          float& outY) const noexcept;
    gfx::Rect DocumentBounds(int docWidth, int docHeight) const noexcept;
    // 文档图像贴到 DocumentBounds 时四角对应的 UV（左上、右上、左下、右下）。
    gfx::QuadUv DocumentUv(int docWidth, int docHeight) const noexcept;
};

} // namespace paint
