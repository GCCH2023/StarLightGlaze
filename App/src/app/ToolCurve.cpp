#include "app/ToolCurve.h"

#include "app/Document.h"
#include "app/Tools.h"
#include "core/Log.h"

#include <algorithm>
#include <cmath>

namespace app
{
namespace
{

// 双击判定的位置容差：系统双击矩形的一半换算到文档像素，缩得越小越宽松。
float DoubleClickReach(const ToolContext& ctx) noexcept
{
    const gfx::Point size = ctx.DoubleClickSize();
    const int reach = (std::max)(size.x, size.y);
    return static_cast<float>(reach) * 0.5f / (std::max)(ctx.Zoom(), 0.05f);
}

} // namespace

bool CurveTool::Press(ToolContext& ctx, float documentX, float documentY)
{
    const Document& document = ctx.Doc();
    // 没有图层时这一下仍然算认领：不落笔，但也不该漏给下面的面板分支。
    if (document.Layers().empty())
    {
        return true;
    }

    const float doubleClickReach = DoubleClickReach(ctx);
    const uint64_t now = ctx.TickCount();

    // 双击收尾后的第二下落在收尾处：吞掉这次按下，不再开一条新曲线。
    if (!m_active && m_finishTick != 0 &&
        now - m_finishTick <= static_cast<uint64_t>(ctx.DoubleClickTime()) &&
        SquaredDistance(m_finishX, m_finishY, documentX, documentY) <=
            doubleClickReach * doubleClickReach)
    {
        m_finishTick = 0;
        return true;
    }

    const int active =
        std::clamp(document.ActiveLayer(), 0, static_cast<int>(document.Layers().size()) - 1);
    if (!m_active)
    {
        if (ctx.LayerLocked(active) || !ctx.LayerVisible(active))
        {
            return true;
        }
        ctx.FlattenText(active);
        if (ctx.WritableLayerPixels() == nullptr)
        {
            SLG_LOG_WARN("curve skipped: layer {} has no pixels", document.ActiveLayer());
            return true;
        }
        m_active = true;
        m_layerId = document.Layers()[static_cast<size_t>(active)].id;
        m_points.clear();
    }
    else if (document.Layers()[static_cast<size_t>(active)].id != m_layerId)
    {
        // 换到别的图层上继续点击：先把原来那条结算，再从当前位置起一条新的。
        Finish(ctx);
        return Press(ctx, documentX, documentY);
    }

    // 双击画布收尾：两次按下间隔在系统双击时间内且位置几乎不动，不再追加点。
    if (!m_points.empty() &&
        now - m_pressTick <= static_cast<uint64_t>(ctx.DoubleClickTime()) &&
        SquaredDistance(m_pressX, m_pressY, documentX, documentY) <=
            doubleClickReach * doubleClickReach)
    {
        m_finishTick = now;
        m_finishX = documentX;
        m_finishY = documentY;
        Finish(ctx);
        return true;
    }

    // 点回首尾锚点视为收尾：先在原地落笔，再结束，不再追加新点。
    const float anchorReach = 6.0f / (std::max)(ctx.Zoom(), 0.05f);
    const float limit = anchorReach * anchorReach;
    if (m_points.size() >= 2 &&
        (SquaredDistance(m_points.front().x, m_points.front().y, documentX, documentY) <= limit ||
         SquaredDistance(m_points.back().x, m_points.back().y, documentX, documentY) <= limit))
    {
        m_finishTick = now;
        m_finishX = documentX;
        m_finishY = documentY;
        Finish(ctx);
        return true;
    }

    VectorShape::CurvePoint point;
    point.x = documentX;
    point.y = documentY;
    point.handleX = documentX;
    point.handleY = documentY;
    m_points.push_back(point);
    m_pressTick = now;
    m_pressX = documentX;
    m_pressY = documentY;
    m_handleDragging = true;
    ctx.Redraw();
    return true;
}

void CurveTool::Drag(ToolContext& ctx, float documentX, float documentY, bool constrain)
{
    if (!m_active || m_points.empty())
    {
        return;
    }
    BendHandle(documentX, documentY, constrain);
    ctx.Redraw();
}

void CurveTool::BendHandle(float documentX, float documentY, bool constrain)
{
    VectorShape::CurvePoint& point = m_points.back();
    float handleX = documentX;
    float handleY = documentY;
    if (constrain)
    {
        const float dx = handleX - point.x;
        const float dy = handleY - point.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length > 0.001f)
        {
            constexpr float kStep = 3.14159265f * 0.25f;
            const float angle = std::round(std::atan2(dy, dx) / kStep) * kStep;
            handleX = point.x + std::cos(angle) * length;
            handleY = point.y + std::sin(angle) * length;
        }
    }
    point.handleX = handleX;
    point.handleY = handleY;
}

void CurveTool::Release(ToolContext&)
{
    // 曲线是多次点击的会话，抬起只结束当前锚点的切线拖动。
    m_handleDragging = false;
}

void CurveTool::Finish(ToolContext& ctx)
{
    m_handleDragging = false;
    if (!m_active)
    {
        return;
    }
    m_active = false;
    if (m_points.size() < 2)
    {
        m_points.clear();
        ctx.Redraw();
        return;
    }

    VectorShape shape;
    shape.tool = kToolCurve;
    shape.startX = m_points.front().x;
    shape.startY = m_points.front().y;
    shape.endX = m_points.back().x;
    shape.endY = m_points.back().y;
    shape.brush = ctx.Brush();
    shape.clip = ctx.Selection();
    shape.points = m_points;
    shape.smoothness = ctx.CurveSmoothness();
    m_points.clear();
    ctx.CommitShape(m_layerId, shape, L"曲线");
    ctx.Redraw();
}

void CurveTool::Cancel(ToolContext& ctx)
{
    if (!m_active)
    {
        return;
    }
    m_active = false;
    m_handleDragging = false;
    m_points.clear();
    ctx.Redraw();
    SLG_LOG_INFO("curve cancelled");
}

} // namespace app
