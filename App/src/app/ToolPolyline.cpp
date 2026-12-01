#include "app/ToolPolyline.h"

#include "app/Document.h"
#include "app/Tools.h"
#include "core/Log.h"

#include <algorithm>

namespace app
{
namespace
{

float DoubleClickReach(const ToolContext& ctx) noexcept
{
    const gfx::Point size = ctx.DoubleClickSize();
    const int reach = (std::max)(size.x, size.y);
    return static_cast<float>(reach) * 0.5f / (std::max)(ctx.Zoom(), 0.05f);
}

} // namespace

bool PolylineTool::Press(ToolContext& ctx, float documentX, float documentY)
{
    const Document& document = ctx.Doc();
    if (document.Layers().empty())
    {
        return true;
    }

    const float doubleClickReach = DoubleClickReach(ctx);
    const uint64_t now = ctx.TickCount();

    // 收尾后的第二下落在原处：吞掉这次按下，不再开一条新折线。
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
            SLG_LOG_WARN("polyline skipped: layer {} has no pixels", document.ActiveLayer());
            return true;
        }
        m_active = true;
        m_layerId = document.Layers()[static_cast<size_t>(active)].id;
        m_points.clear();
        m_cursorX = documentX;
        m_cursorY = documentY;
    }
    else if (document.Layers()[static_cast<size_t>(active)].id != m_layerId)
    {
        // 换到别的图层上继续点击：先把原来那条结算，再从当前位置起一条新的。
        Finish(ctx, false);
        return Press(ctx, documentX, documentY);
    }

    // 双击画布收尾：两次按下间隔在系统双击时间内且位置几乎不动，不再追加顶点。
    if (!m_points.empty() &&
        now - m_pressTick <= static_cast<uint64_t>(ctx.DoubleClickTime()) &&
        SquaredDistance(m_pressX, m_pressY, documentX, documentY) <=
            doubleClickReach * doubleClickReach)
    {
        m_finishTick = now;
        m_finishX = documentX;
        m_finishY = documentY;
        Finish(ctx, false);
        return true;
    }

    // 点回首顶点闭合成多边形；点回末顶点或只有两个顶点时点首顶点都按开放折线收尾。
    const float anchorReach = 6.0f / (std::max)(ctx.Zoom(), 0.05f);
    const float limit = anchorReach * anchorReach;
    if (m_points.size() >= 2)
    {
        const bool firstHit =
            SquaredDistance(m_points.front().x, m_points.front().y, documentX, documentY) <= limit;
        const bool lastHit =
            SquaredDistance(m_points.back().x, m_points.back().y, documentX, documentY) <= limit;
        if (firstHit || lastHit)
        {
            m_finishTick = now;
            m_finishX = documentX;
            m_finishY = documentY;
            Finish(ctx, firstHit && m_points.size() >= 3);
            return true;
        }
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
    m_cursorX = documentX;
    m_cursorY = documentY;
    ctx.Redraw();
    return true;
}

void PolylineTool::Move(ToolContext& ctx, float documentX, float documentY)
{
    if (!m_active)
    {
        return;
    }
    m_cursorX = documentX;
    m_cursorY = documentY;
    ctx.Redraw();
}

void PolylineTool::Finish(ToolContext& ctx, bool close)
{
    if (!m_active)
    {
        return;
    }
    m_active = false;
    if (m_points.size() < 2 || (close && m_points.size() < 3))
    {
        m_points.clear();
        ctx.Redraw();
        return;
    }

    VectorShape shape;
    shape.tool = kToolPolyline;
    shape.startX = m_points.front().x;
    shape.startY = m_points.front().y;
    shape.endX = m_points.back().x;
    shape.endY = m_points.back().y;
    shape.closed = close;
    shape.brush = ctx.Brush();
    shape.clip = ctx.Selection();
    shape.points = m_points;
    m_points.clear();
    ctx.CommitShape(m_layerId, shape, close ? L"多边形" : L"折线");
    ctx.Redraw();
}

void PolylineTool::Cancel(ToolContext& ctx)
{
    if (!m_active)
    {
        return;
    }
    m_active = false;
    m_points.clear();
    ctx.Redraw();
    SLG_LOG_INFO("polyline cancelled");
}

} // namespace app
