#include "app/ToolShape.h"

#include "app/Document.h"
#include "app/Tools.h"
#include "core/Log.h"

#include <algorithm>

namespace app
{

bool ShapeTool::Press(ToolContext& context, float documentX, float documentY)
{
    return Begin(context, documentX, documentY, false);
}

bool ShapeTool::Begin(ToolContext& context, float documentX, float documentY, bool constrain)
{
    const Document& document = context.Doc();
    if (document.Layers().empty())
    {
        // 没有图层时这一下仍然算认领：不落笔，也不该漏给下面的面板分支。
        return true;
    }
    const int active =
        std::clamp(document.ActiveLayer(), 0, static_cast<int>(document.Layers().size()) - 1);
    if (context.LayerLocked(active) || !context.LayerVisible(active))
    {
        return true;
    }
    // 形状落在文字层上时同样先摘掉排版参数，避免下一次重排覆盖描边结果。
    context.FlattenText(active);
    if (context.WritableLayerPixels() == nullptr)
    {
        SLG_LOG_WARN("shape skipped: layer {} has no pixels", document.ActiveLayer());
        return true;
    }

    m_active = true;
    m_layerId = context.ActiveLayerId();
    m_startX = documentX;
    m_startY = documentY;
    m_currentX = documentX;
    m_currentY = documentY;
    m_constrain = constrain;
    context.Redraw();
    return true;
}

void ShapeTool::Drag(ToolContext& context, float documentX, float documentY, bool constrain)
{
    Update(context, documentX, documentY, constrain);
}

void ShapeTool::Update(ToolContext& context, float documentX, float documentY, bool constrain)
{
    if (!m_active)
    {
        return;
    }
    m_currentX = documentX;
    m_currentY = documentY;
    m_constrain = constrain;
    // 拖动期间不改像素：画布上只有一层虚线轮廓，重绘就是全部成本。
    context.Redraw();
}

void ShapeTool::Release(ToolContext& context)
{
    if (!m_active)
    {
        return;
    }
    m_active = false;

    VectorShape shape;
    shape.tool = m_toolId;
    shape.startX = m_startX;
    shape.startY = m_startY;
    shape.endX = m_currentX;
    shape.endY = m_currentY;
    shape.constrain = m_constrain;
    shape.brush = context.Brush();
    shape.clip = context.Selection();
    context.CommitShape(m_layerId, shape, ToolTitleAt(m_toolId));
    context.Redraw();
}

void ShapeTool::Cancel(ToolContext& context)
{
    if (!m_active)
    {
        return;
    }
    // 拖动期间没有写任何像素，丢掉几何就是丢弃整个预览。
    m_active = false;
    context.Redraw();
    SLG_LOG_INFO("shape drag cancelled");
}

} // namespace app
