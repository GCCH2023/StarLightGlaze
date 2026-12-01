#include "ui/DragSession.h"

#include <cmath>

namespace ui
{

void DragSession::Begin(DragKind kind, float x, float y, float thresholdPx)
{
    m_kind = kind;
    m_threshold = thresholdPx;
    // 阈值为 0 的拖拽（分割条）按下就已经在拖了，不需要第一次移动来激活。
    m_dragging = kind != DragKind::None && thresholdPx <= 0.0f;
    m_originX = x;
    m_originY = y;
    m_x = x;
    m_y = y;
    m_deltaX = 0.0f;
    m_deltaY = 0.0f;
}

bool DragSession::Update(float x, float y)
{
    m_deltaX = x - m_x;
    m_deltaY = y - m_y;
    m_x = x;
    m_y = y;

    if (m_kind == DragKind::None || m_dragging)
    {
        return false;
    }
    // 横纵任一方向越过阈值就进入拖动；两轴分开判断，斜着拖也能及时响应。
    if (std::abs(m_x - m_originX) > m_threshold || std::abs(m_y - m_originY) > m_threshold)
    {
        m_dragging = true;
        return true;
    }
    return false;
}

void DragSession::End()
{
    m_kind = DragKind::None;
    m_dragging = false;
    m_threshold = 0.0f;
    m_deltaX = 0.0f;
    m_deltaY = 0.0f;
}

} // namespace ui
