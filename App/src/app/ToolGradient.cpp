#include "app/ToolGradient.h"

#include "app/Document.h"
#include "core/Log.h"
#include "paint/Gradient.h"

#include <algorithm>

namespace app
{

bool GradientTool::Press(ToolContext& context, float documentX, float documentY)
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

    // 渐变落到矢量层上时先把形状固化成像素，渐变本身没有可再编辑的几何；
    // 文字层同理，先摘掉排版参数再落色。
    context.BakeVectorLayer(active);
    context.FlattenText(active);
    if (context.WritableLayerPixels() == nullptr)
    {
        SLG_LOG_WARN("gradient skipped: layer {} has no pixels", document.ActiveLayer());
        return true;
    }

    // 预览每帧都要回到落笔前，没有备份就只能放弃这一笔，避免画上去却撤不掉。
    m_backup = context.BackupLayerPixels();
    if (m_backup == nullptr)
    {
        SLG_LOG_WARN("gradient backup failed: gradient skipped");
        return true;
    }

    m_layerId = context.ActiveLayerId();
    m_startX = documentX;
    m_startY = documentY;
    m_endX = documentX;
    m_endY = documentY;
    m_previewColor = context.BrushColor();
    m_previewRadial = context.GradientRadial();
    m_hasBounds = false;
    m_active = true;
    context.Redraw();
    return true;
}

void GradientTool::Drag(ToolContext& context, float documentX, float documentY, bool)
{
    if (!m_active || m_backup == nullptr)
    {
        return;
    }
    if (documentX == m_endX && documentY == m_endY)
    {
        return;
    }

    paint::BitmapLayer* pixels = context.LayerPixelsById(m_layerId);
    if (pixels == nullptr || m_backup->Width() != pixels->Width() ||
        m_backup->Height() != pixels->Height())
    {
        return;
    }

    // 上一帧的规格必须用当时实际落笔的颜色与形状，不能拿当前状态充数：
    // 否则两帧满色区会被误判成"结果相同"，留下上一帧的颜色。
    paint::GradientSpec previous;
    previous.shape =
        m_previewRadial ? paint::GradientShape::Radial : paint::GradientShape::Linear;
    previous.color = m_previewColor;
    previous.startX = m_startX;
    previous.startY = m_startY;
    previous.endX = m_endX;
    previous.endY = m_endY;

    paint::GradientSpec current = previous;
    current.shape =
        context.GradientRadial() ? paint::GradientShape::Radial : paint::GradientShape::Linear;
    current.color = context.BrushColor();
    current.endX = documentX;
    current.endY = documentY;

    // 只重写两帧结果不同的行段：两帧都落在满色区时颜色相同，不必碰；
    // 拖动一小步时真正变的只有渐变带扫过的一条窄带。
    const paint::GradientPreviewResult result = paint::UpdateGradientPreview(
        *pixels, *m_backup, previous, current, context.Selection().get());

    m_endX = documentX;
    m_endY = documentY;
    m_previewColor = context.BrushColor();
    m_previewRadial = context.GradientRadial();
    if (result.bounds.IsEmpty())
    {
        m_hasBounds = false;
    }
    else
    {
        m_left = static_cast<int>(result.bounds.left);
        m_top = static_cast<int>(result.bounds.top);
        m_right = static_cast<int>(result.bounds.right);
        m_bottom = static_cast<int>(result.bounds.bottom);
        m_hasBounds = true;
    }
    context.Redraw();
}

void GradientTool::Release(ToolContext& context)
{
    Settle(context);
}

void GradientTool::Cancel(ToolContext& context)
{
    if (!m_active)
    {
        return;
    }
    // 真丢弃：预览已经把颜色写进图层了，把落笔前的整层贴回去才算"没画过"。
    if (m_backup != nullptr)
    {
        if (paint::BitmapLayer* pixels = context.LayerPixelsById(m_layerId); pixels != nullptr)
        {
            pixels->CopyFrom(*m_backup);
        }
    }
    m_active = false;
    m_backup.reset();
    m_hasBounds = false;
    context.Redraw();
    SLG_LOG_INFO("gradient cancelled");
}

void GradientTool::Settle(ToolContext& context)
{
    if (!m_active)
    {
        return;
    }
    m_active = false;
    std::shared_ptr<paint::BitmapLayer> backup = std::move(m_backup);
    m_backup.reset();
    if (backup == nullptr || !m_hasBounds)
    {
        m_hasBounds = false;
        return;
    }
    m_hasBounds = false;
    context.RecordPixelRegion(m_layerId, m_left, m_top, m_right, m_bottom, *backup, L"渐变");
}

} // namespace app
