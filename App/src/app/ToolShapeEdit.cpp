#include "app/ToolShapeEdit.h"

#include "app/Document.h"
#include "app/ShapeGeometry.h"
#include "app/Tools.h"
#include "core/Log.h"

#include <algorithm>
#include <utility>

namespace app
{

bool ShapeEditTool::Press(ToolContext& context, float documentX, float documentY)
{
    context.BeginShapeEdit(documentX, documentY, context.ShiftDown());
    return true;
}

bool ShapeEditTool::Start(ToolContext& context, int layerIndex, int shapeIndex, bool movingWhole,
                          bool grabEnd, float documentX, float documentY, int grabPoint,
                          int grabPart)
{
    Document& document = context.Doc();
    if (layerIndex < 0 || layerIndex >= static_cast<int>(document.Layers().size()))
    {
        return false;
    }
    LayerItem& layer = document.Layers()[static_cast<size_t>(layerIndex)];
    if (layer.pixels == nullptr || shapeIndex < 0 ||
        shapeIndex >= static_cast<int>(layer.shapes.size()))
    {
        return false;
    }
    // 拖动期间每帧都要重画缓存，没有落笔前的整层备份就无法回退，这一下宁可不认。
    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->CopyFrom(*layer.pixels))
    {
        SLG_LOG_WARN("shape edit backup failed: drag skipped");
        return false;
    }
    m_backup = std::move(backup);

    const VectorShape& shape = layer.shapes[static_cast<size_t>(shapeIndex)];
    m_dragging = true;
    m_layerId = layer.id;
    m_shapeIndex = shapeIndex;
    m_movingWhole = movingWhole;
    m_grabEnd = grabEnd;
    m_grabPoint = grabPoint;
    m_grabPart = grabPart;
    m_grabX = documentX;
    m_grabY = documentY;
    m_origStartX = shape.startX;
    m_origStartY = shape.startY;
    m_origEndX = shape.endX;
    m_origEndY = shape.endY;
    m_origConstrain = shape.constrain;
    m_origPoints = shape.points;
    m_live = shape;
    m_hasBounds = false;
    UnionShapeBounds(shape, document.Width(), document.Height(), m_hasBounds, m_left, m_top,
                     m_right, m_bottom);
    // 脏区的起点是形状现在的位置，第一帧移动就能只重画新旧两块。
    m_dirtyValid = false;
    ShapeBoundsRect(shape, document.Width(), document.Height(), m_dirtyLeft, m_dirtyTop,
                    m_dirtyRight, m_dirtyBottom);
    m_dirtyValid = m_dirtyRight > m_dirtyLeft && m_dirtyBottom > m_dirtyTop;
    context.Redraw();
    const char* mode = movingWhole ? "move" : (grabPoint >= 0 ? "node" : "handle");
    SLG_LOG_INFO("shape edit drag started: layer {} shape {} ({})", layer.id, shapeIndex, mode);
    return true;
}

void ShapeEditTool::Drag(ToolContext& context, float documentX, float documentY, bool constrain)
{
    if (!m_dragging)
    {
        return;
    }
    // 图层可能在拖动中被重排，按下时记的下标只用来定位，之后一律按 id 找。
    Document& document = context.Doc();
    const int layerIndex = context.LayerIndexById(m_layerId);
    if (layerIndex < 0)
    {
        Finish();
        return;
    }
    LayerItem& layer = document.Layers()[static_cast<size_t>(layerIndex)];
    const size_t shapeIndex = static_cast<size_t>(m_shapeIndex);
    if (layer.kind != LayerKind::Vector || shapeIndex >= layer.shapes.size() ||
        layer.pixels == nullptr)
    {
        Release(context);
        return;
    }
    VectorShape& shape = layer.shapes[shapeIndex];
    if (m_grabPoint >= 0)
    {
        const size_t pointIndex = static_cast<size_t>(m_grabPoint);
        if (pointIndex >= shape.points.size() || pointIndex >= m_origPoints.size())
        {
            Release(context);
            return;
        }
        VectorShape::CurvePoint& node = shape.points[pointIndex];
        const VectorShape::CurvePoint& source = m_origPoints[pointIndex];
        if (m_grabPart == 0)
        {
            // 拖锚点：切线跟着平移，相邻段的曲率不变。
            const float dx = documentX - m_grabX;
            const float dy = documentY - m_grabY;
            node.x = source.x + dx;
            node.y = source.y + dy;
            node.handleX = source.handleX + dx;
            node.handleY = source.handleY + dy;
            shape.startX = shape.points.front().x;
            shape.startY = shape.points.front().y;
            shape.endX = shape.points.back().x;
            shape.endY = shape.points.back().y;
        }
        else if (m_grabPart == 1)
        {
            node.handleX = documentX;
            node.handleY = documentY;
        }
        else
        {
            // 入切线是出切线的镜像，没有单独存储：拖它按镜像换算回去。
            node.handleX = 2.0f * node.x - documentX;
            node.handleY = 2.0f * node.y - documentY;
        }
    }
    else if (m_movingWhole)
    {
        const float dx = documentX - m_grabX;
        const float dy = documentY - m_grabY;
        shape.startX = m_origStartX + dx;
        shape.startY = m_origStartY + dy;
        shape.endX = m_origEndX + dx;
        shape.endY = m_origEndY + dy;
        // 曲线的锚点与切线跟着整体平移，首尾锚点与 start/end 保持一致。
        for (size_t index = 0; index < shape.points.size() && index < m_origPoints.size(); ++index)
        {
            const VectorShape::CurvePoint& source = m_origPoints[index];
            VectorShape::CurvePoint& point = shape.points[index];
            point.x = source.x + dx;
            point.y = source.y + dy;
            point.handleX = source.handleX + dx;
            point.handleY = source.handleY + dy;
        }
    }
    else
    {
        // 拖端点时 Shift 临时接管约束：不按就自由改形，按住才保持等宽/吸附角度。
        shape.constrain = constrain;
        if (m_grabEnd)
        {
            shape.endX = documentX;
            shape.endY = documentY;
        }
        else
        {
            shape.startX = documentX;
            shape.startY = documentY;
        }
    }
    m_live = shape;
    // 选中缓存跟着几何走，面板才继续认为在编辑同一个对象。
    context.NoteShapeGeometry(shape);
    UnionShapeBounds(shape, document.Width(), document.Height(), m_hasBounds, m_left, m_top,
                     m_right, m_bottom);
    // 这一帧只需重画「上一帧位置 ∪ 当前位置」：别的像素没变，不必整层重放。
    int currentLeft = 0;
    int currentTop = 0;
    int currentRight = 0;
    int currentBottom = 0;
    ShapeBoundsRect(shape, document.Width(), document.Height(), currentLeft, currentTop,
                    currentRight, currentBottom);
    const bool currentValid = currentRight > currentLeft && currentBottom > currentTop;
    bool dirtyValid = currentValid;
    int dirtyLeft = currentLeft;
    int dirtyTop = currentTop;
    int dirtyRight = currentRight;
    int dirtyBottom = currentBottom;
    if (m_dirtyValid)
    {
        dirtyLeft = std::min(dirtyLeft, m_dirtyLeft);
        dirtyTop = std::min(dirtyTop, m_dirtyTop);
        dirtyRight = std::max(dirtyRight, m_dirtyRight);
        dirtyBottom = std::max(dirtyBottom, m_dirtyBottom);
        dirtyValid = true;
    }
    if (dirtyValid)
    {
        context.RebuildVectorLayer(layerIndex, dirtyLeft, dirtyTop, dirtyRight, dirtyBottom);
    }
    m_dirtyValid = currentValid;
    m_dirtyLeft = currentLeft;
    m_dirtyTop = currentTop;
    m_dirtyRight = currentRight;
    m_dirtyBottom = currentBottom;
    context.Redraw();
}

void ShapeEditTool::Release(ToolContext& context)
{
    if (!m_dragging)
    {
        return;
    }
    const bool hasBounds = m_hasBounds;
    const int left = m_left;
    const int top = m_top;
    const int right = m_right;
    const int bottom = m_bottom;
    const uint32_t layerId = m_layerId;
    std::shared_ptr<paint::BitmapLayer> backup = Finish();

    const int layerIndex = context.LayerIndexById(layerId);
    if (layerIndex < 0 || backup == nullptr)
    {
        context.Redraw();
        return;
    }
    LayerItem& layer = context.Doc().Layers()[static_cast<size_t>(layerIndex)];
    const size_t shapeIndex = static_cast<size_t>(m_shapeIndex);
    if (shapeIndex >= layer.shapes.size())
    {
        context.Redraw();
        return;
    }
    const VectorShape& shape = layer.shapes[shapeIndex];
    if (!(shape == m_live))
    {
        // 几何已被别的操作换掉，这一步不再代表原来那次拖动。
        context.DropShapeSelection();
        context.Redraw();
        return;
    }
    const bool changed = shape.startX != m_origStartX || shape.startY != m_origStartY ||
                         shape.endX != m_origEndX || shape.endY != m_origEndY ||
                         shape.constrain != m_origConstrain || shape.points != m_origPoints;
    if (!changed)
    {
        context.Redraw();
        return;
    }
    context.RecordShapeEdit(layerId, *backup, hasBounds, left, top, right, bottom, L"编辑形状");
    context.Redraw();
}

void ShapeEditTool::Cancel(ToolContext& context)
{
    if (!m_dragging)
    {
        return;
    }
    const bool hasBounds = m_hasBounds;
    const int left = m_left;
    const int top = m_top;
    const int right = m_right;
    const int bottom = m_bottom;
    const uint32_t layerId = m_layerId;
    const int shapeIndex = m_shapeIndex;
    Finish();

    const int layerIndex = context.LayerIndexById(layerId);
    if (layerIndex >= 0)
    {
        LayerItem& layer = context.Doc().Layers()[static_cast<size_t>(layerIndex)];
        const size_t index = static_cast<size_t>(shapeIndex);
        if (layer.kind == LayerKind::Vector && index < layer.shapes.size() &&
            layer.pixels != nullptr)
        {
            VectorShape& shape = layer.shapes[index];
            shape.startX = m_origStartX;
            shape.startY = m_origStartY;
            shape.endX = m_origEndX;
            shape.endY = m_origEndY;
            shape.constrain = m_origConstrain;
            shape.points = m_origPoints;
            context.NoteShapeGeometry(shape);
            // 回到原位只需重画这次拖动碰过的范围。
            if (hasBounds)
            {
                context.RebuildVectorLayer(layerIndex, left, top, right, bottom);
            }
        }
    }
    context.Redraw();
    SLG_LOG_INFO("shape edit cancelled");
}

std::shared_ptr<paint::BitmapLayer> ShapeEditTool::Finish() noexcept
{
    m_dragging = false;
    m_grabPoint = -1;
    m_grabPart = 0;
    m_dirtyValid = false;
    m_hasBounds = false;
    std::shared_ptr<paint::BitmapLayer> backup = std::move(m_backup);
    m_backup.reset();
    return backup;
}

bool ShapeEditTool::BeginProperty(ToolContext& context, int layerIndex, int shapeIndex)
{
    Document& document = context.Doc();
    if (layerIndex < 0 || layerIndex >= static_cast<int>(document.Layers().size()))
    {
        return false;
    }
    LayerItem& layer = document.Layers()[static_cast<size_t>(layerIndex)];
    if (layer.kind != LayerKind::Vector || layer.pixels == nullptr || shapeIndex < 0 ||
        shapeIndex >= static_cast<int>(layer.shapes.size()))
    {
        return false;
    }
    // 拖动中每帧都要重画缓存，没有落笔前的整层备份就无法回退，这一段宁可不认。
    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->CopyFrom(*layer.pixels))
    {
        SLG_LOG_WARN("shape property backup failed: drag skipped");
        return false;
    }
    const VectorShape& shape = layer.shapes[static_cast<size_t>(shapeIndex)];
    m_propertyBackup = std::move(backup);
    m_propertyEditing = true;
    m_propertyLayerId = layer.id;
    m_propertyShapeIndex = shapeIndex;
    m_propertyOrigRadius = shape.brush.radius;
    m_propertyOrigSmooth = shape.smoothness;
    m_propertyOrigCorner = shape.cornerRadius;
    m_propertyOrigThickness = shape.thickness;
    m_propertyLive = shape;
    m_propertyHasBounds = false;
    UnionShapeBounds(shape, document.Width(), document.Height(), m_propertyHasBounds,
                     m_propertyLeft, m_propertyTop, m_propertyRight, m_propertyBottom);
    return true;
}

VectorShape* ShapeEditTool::LocateProperty(ToolContext& context, int& layerIndex)
{
    // 拖动中图层会重排，一律按 id 找；找不到就当这一段作废。
    layerIndex = context.LayerIndexById(m_propertyLayerId);
    if (layerIndex < 0)
    {
        return nullptr;
    }
    LayerItem& layer = context.Doc().Layers()[static_cast<size_t>(layerIndex)];
    const size_t index = static_cast<size_t>(m_propertyShapeIndex);
    if (layer.kind != LayerKind::Vector || layer.pixels == nullptr || index >= layer.shapes.size())
    {
        return nullptr;
    }
    return &layer.shapes[index];
}

void ShapeEditTool::SetProperty(ToolContext& context, Property property, float position)
{
    if (!m_propertyEditing)
    {
        return;
    }
    int layerIndex = -1;
    VectorShape* shape = LocateProperty(context, layerIndex);
    if (shape == nullptr)
    {
        return;
    }
    switch (property)
    {
    case Property::Size:
        // 与笔刷大小共用同一条曲线：拖到同一位置，选中粗细与新建时一致。
        shape->brush.radius = context.StrokeRadiusAt(position);
        break;
    case Property::Smooth:
        // 平滑度只对曲线有意义：别的对象上没有这一行，滑杆消息来了也不改。
        if (shape->tool != kToolCurve)
        {
            return;
        }
        shape->smoothness = std::clamp(position, 0.0f, 1.0f);
        break;
    case Property::Corner:
        // 圆角只对矩形与折线有意义：直线/椭圆/曲线的角上没有可倒的圆弧。
        if (shape->tool != kToolRect && shape->tool != kToolPolyline)
        {
            return;
        }
        shape->cornerRadius = context.CornerRadiusAt(position);
        break;
    case Property::Thickness:
        shape->thickness = context.ThicknessAt(position);
        break;
    }
    m_propertyLive = *shape;
    // 选中缓存跟着参数走，面板上的数值与颜色块才继续对得上。
    context.NoteShapeGeometry(*shape);
    // 参数变化只影响这条形状自己覆盖的范围，别的像素不用重放。
    Document& document = context.Doc();
    UnionShapeBounds(*shape, document.Width(), document.Height(), m_propertyHasBounds,
                     m_propertyLeft, m_propertyTop, m_propertyRight, m_propertyBottom);
    context.RebuildVectorLayer(layerIndex, m_propertyLeft, m_propertyTop, m_propertyRight,
                               m_propertyBottom);
    context.Redraw();
}

void ShapeEditTool::EndProperty(ToolContext& context)
{
    if (!m_propertyEditing)
    {
        return;
    }
    m_propertyEditing = false;
    std::shared_ptr<paint::BitmapLayer> backup = std::move(m_propertyBackup);
    m_propertyBackup.reset();
    const bool hasBounds = m_propertyHasBounds;
    m_propertyHasBounds = false;

    int layerIndex = -1;
    VectorShape* shape = LocateProperty(context, layerIndex);
    if (backup == nullptr || shape == nullptr)
    {
        context.Redraw();
        return;
    }
    if (!(*shape == m_propertyLive))
    {
        // 几何已被撤销/重做换掉：这一步不再代表刚才那段拖动。
        context.Redraw();
        return;
    }
    // 一次拖动只碰一个滑块；按哪个参数变了决定这一步的名字。
    const wchar_t* label = nullptr;
    if (shape->brush.radius != m_propertyOrigRadius)
    {
        label = L"描边粗细";
        SLG_LOG_INFO("shape size changed: layer {} shape {} ({:.1f} px)", m_propertyLayerId,
                    m_propertyShapeIndex, static_cast<double>(shape->brush.radius));
    }
    else if (shape->smoothness != m_propertyOrigSmooth)
    {
        label = L"曲线平滑度";
        SLG_LOG_INFO("curve smoothness changed: layer {} shape {} ({:.0f}%)", m_propertyLayerId,
                    m_propertyShapeIndex, static_cast<double>(shape->smoothness) * 100.0);
    }
    else if (shape->cornerRadius != m_propertyOrigCorner)
    {
        label = L"圆角半径";
        SLG_LOG_INFO("shape corner radius changed: layer {} shape {} ({:.0f} px)",
                    m_propertyLayerId, m_propertyShapeIndex,
                    static_cast<double>(shape->cornerRadius));
    }
    else if (shape->thickness != m_propertyOrigThickness)
    {
        label = L"挤出厚度";
        SLG_LOG_INFO("shape thickness changed: layer {} shape {} ({:.0f} px)", m_propertyLayerId,
                    m_propertyShapeIndex, static_cast<double>(shape->thickness));
    }
    if (label != nullptr)
    {
        context.RecordShapeEdit(m_propertyLayerId, *backup, hasBounds, m_propertyLeft,
                                m_propertyTop, m_propertyRight, m_propertyBottom, label);
    }
    context.Redraw();
}

} // namespace app
