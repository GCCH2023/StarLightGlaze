#include "app/Application.h"

#include "app/AppMetrics.h"
#include "app/ApplicationInternal.h"
#include "ui/ListPanel.h"
#include "app/Path2D.h"
#include "app/ShapeGeometry.h"
#include "app/Tools.h"
#include "app/ToolCurve.h"
#include "app/ToolShape.h"
#include "app/ToolShapeEdit.h"
#include "app/ToolPolyline.h"
#include "core/Log.h"
#include "paint/PolygonFill.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

namespace app
{
namespace
{

// 按对象参数求值：基础轮廓之后接圆角修改器。矩形与折线支持圆角，其它工具忽略半径。
// 半径为 0 时只走基础轮廓，线段顺序与旧版逐点展开完全一致。
void BuildShapePath(const VectorShape& shape, Path2D& path)
{
    BuildShapeOutline(shape.tool, shape.startX, shape.startY, shape.endX, shape.endY,
                      shape.constrain, shape.points, path, shape.smoothness, shape.closed);
    if (shape.tool == kToolRect || shape.tool == kToolPolyline)
    {
        ApplyRoundCorners(path, shape.cornerRadius);
    }
}

// 按路径的线段顺序遍历：闭合路径在末尾补上回到首点的一段。
template <typename Fn>
void ForEachPathSegment(const Path2D& path, Fn&& fn)
{
    for (size_t index = 1; index < path.points.size(); ++index)
    {
        fn(path.points[index - 1], path.points[index]);
    }
    if (path.closed && path.points.size() > 1)
    {
        fn(path.points.back(), path.points.front());
    }
}

// 奇偶规则判断点是否在闭合路径内部；只用于挤出后实心区域的命中测试。
bool PointInPolygon(const std::vector<PathPoint>& points, float x, float y) noexcept
{
    bool inside = false;
    for (size_t index = 0, previous = points.size() - 1; index < points.size();
         previous = index++)
    {
        const PathPoint& a = points[index];
        const PathPoint& b = points[previous];
        if ((a.y > y) != (b.y > y) &&
            x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x)
        {
            inside = !inside;
        }
    }
    return inside;
}

// 形状实际覆盖范围在路径外接矩形之外还要多出的距离。
// 挤出厚度与笔刷半径都可能决定这个范围，取两者较大的那个。
float ShapeReach(const app::VectorShape& shape) noexcept
{
    return std::max({ shape.brush.radius, shape.thickness, 0.5f }) + 1.0f;
}

// 点到线段的最短距离平方：矢量橡皮按"碰到路径"判断整条形状是否被擦掉。
float DistanceSquaredToSegment(float x, float y, float ax, float ay, float bx, float by) noexcept
{
    const float dx = bx - ax;
    const float dy = by - ay;
    const float lengthSquared = dx * dx + dy * dy;
    float t = 0.0f;
    if (lengthSquared > 1e-6f)
    {
        t = std::clamp(((x - ax) * dx + (y - ay) * dy) / lengthSquared, 0.0f, 1.0f);
    }
    const float offsetX = ax + dx * t - x;
    const float offsetY = ay + dy * t - y;
    return offsetX * offsetX + offsetY * offsetY;
}

bool ShapePathHit(const app::VectorShape& shape, float x, float y, float reach)
{
    Path2D path;
    BuildShapePath(shape, path);
    // 挤出后的闭合形状内部也是实心的：点在轮廓内同样算命中。
    if (shape.thickness > 0.0f && path.closed && path.points.size() >= 3 &&
        PointInPolygon(path.points, x, y))
    {
        return true;
    }
    const float limit = reach * reach;
    if (path.points.size() < 2)
    {
        return path.points.size() == 1 &&
               DistanceSquaredToSegment(x, y, path.points.front().x, path.points.front().y,
                                        path.points.front().x, path.points.front().y) <= limit;
    }
    bool hit = false;
    ForEachPathSegment(path,
                       [&](const PathPoint& from, const PathPoint& to)
                       {
                           if (DistanceSquaredToSegment(x, y, from.x, from.y, to.x, to.y) <= limit)
                           {
                               hit = true;
                           }
                       });
    return hit;
}

// 按形状自己的路径与笔刷参数描边；落笔与整层重画共用这一条路径。
// 厚度 > 0 时改为填充沿路径挤出的实心区域，不再叠笔刷描边。
void StrokeShapeInto(paint::BitmapLayer& target, const app::VectorShape& shape,
                     const paint::TextureMap& tip, const paint::TextureMap& paper,
                     const paint::BitmapLayer* sampleFrom)
{
    Path2D path;
    BuildShapePath(shape, path);
    if (path.points.size() < 2)
    {
        return;
    }
    if (shape.thickness > 0.0f)
    {
        std::vector<std::vector<PathPoint>> extruded;
        BuildExtrudedFill(path, shape.thickness, extruded);
        if (!extruded.empty())
        {
            std::vector<std::vector<paint::FillPoint>> polygons;
            polygons.reserve(extruded.size());
            for (const std::vector<PathPoint>& source : extruded)
            {
                std::vector<paint::FillPoint> polygon;
                polygon.reserve(source.size());
                for (const PathPoint& point : source)
                {
                    polygon.push_back({ point.x, point.y });
                }
                polygons.push_back(std::move(polygon));
            }
            // 实色填充沿用笔刷颜色、不透明度与稀释；纹理/混色只对笔刷描边有意义。
            const float opacity =
                std::clamp(shape.brush.opacity, 0.0f, 1.0f) *
                (1.0f - std::clamp(shape.brush.dilution, 0.0f, 1.0f) * 0.7f);
            paint::FillPolygonUnion(target, polygons, shape.brush.color, opacity,
                                    shape.clip.get());
        }
        return;
    }
    float minX = path.points.front().x;
    float minY = path.points.front().y;
    float maxX = path.points.front().x;
    float maxY = path.points.front().y;
    for (const PathPoint& point : path.points)
    {
        minX = std::min(minX, point.x);
        minY = std::min(minY, point.y);
        maxX = std::max(maxX, point.x);
        maxY = std::max(maxY, point.y);
    }
    paint::PickupColor pickup{};
    ForEachPathSegment(path,
                       [&](const PathPoint& from, const PathPoint& to)
                       {
                           target.StrokeTo(from.x, from.y, to.x, to.y, shape.brush, false,
                                           1.0f, &tip, &paper, &pickup, sampleFrom,
                                           shape.clip.get());
                       });
    // 单击不拖动（或椭圆退化成一点）时路径长度为 0，补一个圆点。
    if (maxX - minX < 0.01f && maxY - minY < 0.01f)
    {
        target.Dab(path.points.front().x, path.points.front().y, shape.brush, false, 1.0f,
                   &tip, &paper, &pickup, sampleFrom, shape.clip.get());
    }
}

void ShapePathBounds(const app::VectorShape& shape, float& minX, float& minY, float& maxX,
                     float& maxY)
{
    Path2D path;
    BuildShapePath(shape, path);
    minX = path.points.empty() ? 0.0f : path.points.front().x;
    minY = path.points.empty() ? 0.0f : path.points.front().y;
    maxX = minX;
    maxY = minY;
    for (const PathPoint& point : path.points)
    {
        minX = std::min(minX, point.x);
        minY = std::min(minY, point.y);
        maxX = std::max(maxX, point.x);
        maxY = std::max(maxY, point.y);
    }
}

} // namespace

// 描边覆盖范围：路径外接矩形按笔刷半径与纹理余量外扩，再夹进文档。
void ShapeBoundsRect(const app::VectorShape& shape, int width, int height, int& left, int& top,
                     int& right, int& bottom)
{
    float minX = 0.0f;
    float minY = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
    ShapePathBounds(shape, minX, minY, maxX, maxY);
    const float reach = ShapeReach(shape);
    left = std::clamp(static_cast<int>(std::floor(minX - reach)), 0, width);
    top = std::clamp(static_cast<int>(std::floor(minY - reach)), 0, height);
    right = std::clamp(static_cast<int>(std::ceil(maxX + reach)), 0, width);
    bottom = std::clamp(static_cast<int>(std::ceil(maxY + reach)), 0, height);
}

// 矢量橡皮与形状编辑共用，改动范围取新旧几何的并集。
void UnionShapeBounds(const app::VectorShape& shape, int width, int height, bool& hasBounds,
                      int& left, int& top, int& right, int& bottom)
{
    int shapeLeft = 0;
    int shapeTop = 0;
    int shapeRight = 0;
    int shapeBottom = 0;
    ShapeBoundsRect(shape, width, height, shapeLeft, shapeTop, shapeRight, shapeBottom);
    if (shapeRight <= shapeLeft || shapeBottom <= shapeTop)
    {
        return;
    }
    if (!hasBounds)
    {
        left = shapeLeft;
        top = shapeTop;
        right = shapeRight;
        bottom = shapeBottom;
        hasBounds = true;
        return;
    }
    left = std::min(left, shapeLeft);
    top = std::min(top, shapeTop);
    right = std::max(right, shapeRight);
    bottom = std::max(bottom, shapeBottom);
}

namespace
{

float DistanceSquared(float ax, float ay, float bx, float by) noexcept
{
    const float dx = bx - ax;
    const float dy = by - ay;
    return dx * dx + dy * dy;
}

// 编辑时的命中范围按屏幕距离折算：细笔画的形状也能稳稳点中。
float ShapeHitReach(const app::VectorShape& shape, float zoom) noexcept
{
    return std::max({ shape.brush.radius, shape.thickness, 0.5f }) +
           6.0f / std::max(zoom, 0.05f);
}

} // namespace

bool Application::CommitShapeStroke(uint32_t layerId, const app::VectorShape& shape,
                                    std::wstring label)
{
    const int index = LayerIndexOfId(layerId);
    paint::BitmapLayer* pixels = LayerPixels(index);
    if (index < 0 || pixels == nullptr)
    {
        return false;
    }

    Path2D path;
    BuildShapePath(shape, path);
    if (path.points.size() < 2)
    {
        return false;
    }

    // 覆盖范围：路径外接矩形再按笔刷半径或挤出厚度向外扩。
    const float reach = ShapeReach(shape);
    float minX = path.points.front().x;
    float minY = path.points.front().y;
    float maxX = path.points.front().x;
    float maxY = path.points.front().y;
    for (const PathPoint& point : path.points)
    {
        minX = std::min(minX, point.x);
        minY = std::min(minY, point.y);
        maxX = std::max(maxX, point.x);
        maxY = std::max(maxY, point.y);
    }
    const int left = std::clamp(static_cast<int>(std::floor(minX - reach)), 0, pixels->Width());
    const int top = std::clamp(static_cast<int>(std::floor(minY - reach)), 0, pixels->Height());
    const int right = std::clamp(static_cast<int>(std::ceil(maxX + reach)), 0, pixels->Width());
    const int bottom = std::clamp(static_cast<int>(std::ceil(maxY + reach)), 0, pixels->Height());
    if (right <= left || bottom <= top)
    {
        return false;
    }

    // 描边会改写这一片像素：先按区域备份，混色/色延伸也从这份备份取色。
    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->GrowTo(left, top, right, bottom, *pixels))
    {
        SLG_LOG_WARN("shape backup failed: shape skipped");
        return false;
    }

    StrokeShapeInto(*pixels, shape, m_brushTip, m_paper, backup.get());

    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    const bool vectorLayer = layer.kind == app::LayerKind::Vector;
    if (vectorLayer)
    {
        // 对象先入列表，再按像素差异决定这一步只需要结构历史还是附带补丁。
        layer.shapes.push_back(shape);
    }

    PixelPatch patch;
    patch.layerId = layerId;
    patch.left = left;
    patch.top = top;
    patch.right = right;
    patch.bottom = bottom;
    const int beforeLeft = left - backup->OriginX();
    const int beforeTop = top - backup->OriginY();
    const int beforeRight = right - backup->OriginX();
    const int beforeBottom = bottom - backup->OriginY();
    if (beforeLeft >= 0 && beforeTop >= 0 && beforeRight <= backup->Width() &&
        beforeBottom <= backup->Height())
    {
        patch.before = backup->ReadArea(beforeLeft, beforeTop, beforeRight, beforeBottom);
        patch.after = pixels->ReadArea(left, top, right, bottom);
        if (!patch.before.empty() && patch.before != patch.after)
        {
            std::vector<PixelPatch> patches;
            patches.push_back(std::move(patch));
            RecordHistory(std::move(patches), std::move(label));
            return true;
        }
    }
    // 选区把形状完全裁掉时像素没变，但矢量层多了一个对象，照样记一步。
    if (vectorLayer)
    {
        RecordHistory(std::move(label));
    }
    return true;
}

void Application::BakeVectorLayer(int index)
{
    if (index < 0 || index >= static_cast<int>(m_document.Layers().size()))
    {
        return;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    if (layer.kind != app::LayerKind::Vector)
    {
        return;
    }
    // 像素缓存已经是所有形状的最终结果：去掉对象列表就固化成普通图层。
    layer.kind = app::LayerKind::Raster;
    layer.shapes.clear();
    if (m_appUi.layersPanel != nullptr)
    {
        m_appUi.layersPanel->SetRows(BuildLayerRows());
    }
}

void Application::BakeActiveVectorLayer()
{
    if (m_document.Layers().empty())
    {
        return;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    BakeVectorLayer(index);
}

bool Application::CanRasterizeActiveLayer() const
{
    if (m_document.Layers().empty())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    return m_document.Layers()[static_cast<size_t>(index)].kind == app::LayerKind::Vector;
}

bool Application::RasterizeActiveLayer()
{
    if (!CanRasterizeActiveLayer())
    {
        return false;
    }
    const int index = std::clamp(m_document.ActiveLayer(), 0,
                                 static_cast<int>(m_document.Layers().size()) - 1);
    BakeVectorLayer(index);
    RecordHistory(L"栅格化图层");
    BuildLayout();
    SLG_LOG_INFO("vector layer rasterized: {}", m_document.Layers()[static_cast<size_t>(index)].id);
    Invalidate();
    return true;
}

void Application::RebuildVectorLayerPixels(app::LayerItem& layer)
{
    RebuildVectorLayerPixelsIn(layer, 0, 0, m_document.Width(), m_document.Height());
}

void Application::RebuildVectorLayerPixelsIn(app::LayerItem& layer, int left, int top, int right,
                                             int bottom)
{
    if (layer.pixels == nullptr || m_document.Width() <= 0 || m_document.Height() <= 0)
    {
        return;
    }
    const int clampedLeft = std::clamp(left, 0, m_document.Width());
    const int clampedTop = std::clamp(top, 0, m_document.Height());
    const int clampedRight = std::clamp(right, 0, m_document.Width());
    const int clampedBottom = std::clamp(bottom, 0, m_document.Height());
    if (clampedRight <= clampedLeft || clampedBottom <= clampedTop)
    {
        return;
    }
    if (m_vectorScratch.Width() != m_document.Width() ||
        m_vectorScratch.Height() != m_document.Height())
    {
        if (!m_vectorScratch.Reset(m_document.Width(), m_document.Height()))
        {
            SLG_LOG_WARN("vector rebuild failed: pixel allocation failed");
            return;
        }
    }
    // 描边混色会读回目标位图上已有的像素，采样范围能探出脏区一个笔刷半径。
    // 外扩一圈一起重画，脏区边缘才有正确的底色可采；最后只把中间那块写回图层。
    const int pad = static_cast<int>(kMaxBrushRadius) + 16;
    const int padLeft = std::max(clampedLeft - pad, 0);
    const int padTop = std::max(clampedTop - pad, 0);
    const int padRight = std::min(clampedRight + pad, m_document.Width());
    const int padBottom = std::min(clampedBottom + pad, m_document.Height());
    m_vectorScratch.ClearArea(padLeft, padTop, padRight, padBottom);
    for (const app::VectorShape& shape : layer.shapes)
    {
        // 不相交的形状在脏区里没有像素，跳过可以省掉绝大部分落笔开销。
        float minX = 0.0f;
        float minY = 0.0f;
        float maxX = 0.0f;
        float maxY = 0.0f;
        ShapePathBounds(shape, minX, minY, maxX, maxY);
        const float reach = ShapeReach(shape);
        if (maxX + reach < static_cast<float>(padLeft) ||
            minX - reach > static_cast<float>(padRight) ||
            maxY + reach < static_cast<float>(padTop) ||
            minY - reach > static_cast<float>(padBottom))
        {
            continue;
        }
        StrokeShapeInto(m_vectorScratch, shape, m_brushTip, m_paper, nullptr);
    }
    layer.pixels->WriteAreaFrom(clampedLeft, clampedTop, clampedRight, clampedBottom,
                                m_vectorScratch.Pixels(), m_vectorScratch.RowPitch());
}

void Application::ExpandVectorEraseBounds(const app::VectorShape& shape)
{
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), m_vectorEraseHasBounds,
                     m_vectorEraseLeft, m_vectorEraseTop, m_vectorEraseRight,
                     m_vectorEraseBottom);
}

bool Application::VectorEraseAt(float documentX, float documentY)
{
    const int index = LayerIndexOfId(m_vectorEraseLayerId);
    if (index < 0)
    {
        return false;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(index)];
    bool removed = false;
    // 本次删掉的形状占的范围：被它盖住的形状只在那些像素上需要重画。
    bool erasedValid = false;
    int erasedLeft = 0;
    int erasedTop = 0;
    int erasedRight = 0;
    int erasedBottom = 0;
    for (auto item = layer.shapes.begin(); item != layer.shapes.end();)
    {
        if (ShapePathHit(*item, documentX, documentY,
                         std::max({ m_brush.radius, item->thickness, 0.5f }) + 1.0f))
        {
            ExpandVectorEraseBounds(*item);
            UnionShapeBounds(*item, m_document.Width(), m_document.Height(), erasedValid, erasedLeft,
                             erasedTop, erasedRight, erasedBottom);
            item = layer.shapes.erase(item);
            removed = true;
            continue;
        }
        ++item;
    }
    if (removed && erasedValid)
    {
        // 后面的形状可能盖在被删形状上，按剩余对象顺序只重画这一块。
        RebuildVectorLayerPixelsIn(layer, erasedLeft, erasedTop, erasedRight, erasedBottom);
    }
    return removed;
}

void Application::BeginVectorEraseAt(float documentX, float documentY)
{
    if (m_document.Layers().empty())
    {
        return;
    }
    const int active = std::clamp(m_document.ActiveLayer(), 0,
                                  static_cast<int>(m_document.Layers().size()) - 1);
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(active)];
    if (LayerEffectivelyLocked(active) || !LayerEffectivelyVisible(active) ||
        layer.pixels == nullptr)
    {
        return;
    }
    m_vectorEraseBackup = std::make_shared<paint::BitmapLayer>();
    if (!m_vectorEraseBackup->CopyFrom(*layer.pixels))
    {
        SLG_LOG_WARN("vector erase backup failed: erase skipped");
        m_vectorEraseBackup.reset();
        return;
    }
    m_vectorErasing = true;
    // 借用普通笔画的会话，消息层才能继续送移动与松开。
    BeginToolSession(ToolSession::Stroke);
    m_vectorEraseLayerId = layer.id;
    m_vectorEraseHasBounds = false;
    VectorEraseAt(documentX, documentY);
    Invalidate();
    SLG_LOG_INFO("vector erase started: layer {} ({} shapes)", layer.id, layer.shapes.size());
}

void Application::ContinueVectorEraseAt(float documentX, float documentY)
{
    if (!m_vectorErasing)
    {
        return;
    }
    if (VectorEraseAt(documentX, documentY))
    {
        Invalidate();
    }
}

void Application::EndVectorErase()
{
    EndToolSession(ToolSession::Stroke);
    m_vectorErasing = false;
    std::shared_ptr<paint::BitmapLayer> backup = std::move(m_vectorEraseBackup);
    m_vectorEraseBackup.reset();
    const bool hasBounds = m_vectorEraseHasBounds;
    m_vectorEraseHasBounds = false;
    if (!hasBounds || backup == nullptr)
    {
        Invalidate();
        return;
    }
    const int index = LayerIndexOfId(m_vectorEraseLayerId);
    paint::BitmapLayer* pixels = LayerPixels(index);
    if (pixels == nullptr)
    {
        Invalidate();
        return;
    }
    PixelPatch patch;
    patch.layerId = m_vectorEraseLayerId;
    patch.left = std::clamp(m_vectorEraseLeft, 0, pixels->Width());
    patch.top = std::clamp(m_vectorEraseTop, 0, pixels->Height());
    patch.right = std::clamp(m_vectorEraseRight, 0, pixels->Width());
    patch.bottom = std::clamp(m_vectorEraseBottom, 0, pixels->Height());
    if (patch.right > patch.left && patch.bottom > patch.top)
    {
        patch.before = backup->ReadArea(patch.left, patch.top, patch.right, patch.bottom);
        patch.after = pixels->ReadArea(patch.left, patch.top, patch.right, patch.bottom);
        if (!patch.before.empty() && patch.before != patch.after)
        {
            std::vector<PixelPatch> patches;
            patches.push_back(std::move(patch));
            RecordHistory(std::move(patches), L"擦除形状");
        }
    }
    Invalidate();
}

int Application::SelectedShapeIndex() const
{
    if (m_shapeEditSelected < 0 || m_state.activeTool != kToolShapeEdit || m_document.Layers().empty())
    {
        return -1;
    }
    const int active =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(active)];
    if (layer.id != m_shapeEditSelectedLayer || layer.kind != app::LayerKind::Vector)
    {
        return -1;
    }
    const size_t index = static_cast<size_t>(m_shapeEditSelected);
    // 撤销/重做会换掉整个形状列表：下标还指向同几何的对象才算没失效。
    if (index >= layer.shapes.size() || !(layer.shapes[index] == m_shapeEditSelectedShape))
    {
        return -1;
    }
    return m_shapeEditSelected;
}

bool Application::SelectedShapeIsCurve() const
{
    const int shapeIndex = SelectedShapeIndex();
    if (shapeIndex < 0)
    {
        return false;
    }
    const int active =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    return m_document.Layers()[static_cast<size_t>(active)]
               .shapes[static_cast<size_t>(shapeIndex)]
               .tool == kToolCurve;
}

bool Application::SelectedShapeHasCorners() const
{
    const int shapeIndex = SelectedShapeIndex();
    if (shapeIndex < 0)
    {
        return false;
    }
    const int active =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    const int tool = m_document.Layers()[static_cast<size_t>(active)]
                         .shapes[static_cast<size_t>(shapeIndex)]
                         .tool;
    return tool == kToolRect || tool == kToolPolyline;
}

void Application::ClearShapeSelection()
{
    m_shapeEditSelected = -1;
    m_shapeEditSelectedLayer = 0;
    m_shapeEditSelectedShape = {};
    m_shapeEditSelectedPoint = -1;
}

void Application::RefreshShapeSelection()
{
    // 拖动中撤销会把缓存与手上这步对不上，交给 EndShapeEdit 自己失效。
    if (ShapeEdit().Dragging() || m_state.activeTool != kToolShapeEdit ||
        m_shapeEditSelected < 0 ||
        m_document.Layers().empty())
    {
        return;
    }
    const int active =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(active)];
    const size_t index = static_cast<size_t>(m_shapeEditSelected);
    if (layer.id != m_shapeEditSelectedLayer || layer.kind != app::LayerKind::Vector ||
        index >= layer.shapes.size())
    {
        ClearShapeSelection();
        return;
    }
    // 同一位置的对象只是几何版本换了：更新比对基准，选中状态延续。
    m_shapeEditSelectedShape = layer.shapes[index];
    if (m_shapeEditSelectedPoint >= static_cast<int>(layer.shapes[index].points.size()))
    {
        m_shapeEditSelectedPoint = -1;
    }
}

bool Application::ShapeEditHitAt(float documentX, float documentY) const
{
    if (ShapeEdit().Dragging())
    {
        return true;
    }
    if (m_document.Layers().empty())
    {
        return false;
    }
    const int active =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    const app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(active)];
    if (layer.kind != app::LayerKind::Vector || LayerEffectivelyLocked(active) ||
        !LayerEffectivelyVisible(active))
    {
        return false;
    }
    const int selected = SelectedShapeIndex();
    if (selected >= 0)
    {
        const app::VectorShape& shape = layer.shapes[static_cast<size_t>(selected)];
        const float handleReach = 7.0f / std::max(m_view.zoom, 0.05f);
        const float limit = handleReach * handleReach;
        if (shape.tool == kToolCurve)
        {
            for (const app::VectorShape::CurvePoint& node : shape.points)
            {
                if (DistanceSquared(node.x, node.y, documentX, documentY) <= limit ||
                    DistanceSquared(node.handleX, node.handleY, documentX, documentY) <= limit ||
                    DistanceSquared(2.0f * node.x - node.handleX, 2.0f * node.y - node.handleY,
                                   documentX, documentY) <= limit)
                {
                    return true;
                }
            }
        }
        else if (shape.tool == kToolPolyline)
        {
            for (const app::VectorShape::CurvePoint& node : shape.points)
            {
                if (DistanceSquared(node.x, node.y, documentX, documentY) <= limit)
                {
                    return true;
                }
            }
        }
        else if (DistanceSquared(shape.startX, shape.startY, documentX, documentY) <= limit ||
                 DistanceSquared(shape.endX, shape.endY, documentX, documentY) <= limit)
        {
            return true;
        }
    }
    for (auto item = layer.shapes.rbegin(); item != layer.shapes.rend(); ++item)
    {
        if (ShapePathHit(*item, documentX, documentY, ShapeHitReach(*item, m_view.zoom)))
        {
            return true;
        }
    }
    return false;
}

void Application::BeginShapeEditAt(float documentX, float documentY, bool constrain)
{
    (void)constrain;
    if (m_state.activeTool != kToolShapeEdit || m_document.Layers().empty())
    {
        return;
    }
    const int active =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(active)];
    const bool hadSection = SelectedShapeIndex() >= 0;
    const bool editable = !LayerEffectivelyLocked(active) && LayerEffectivelyVisible(active) &&
                          layer.kind == app::LayerKind::Vector && layer.pixels != nullptr;
    if (!editable)
    {
        ClearShapeSelection();
        if (hadSection)
        {
            BuildLayout();
        }
        Invalidate();
        return;
    }

    // 双击判定与曲线插入共用：记录上一次按下的时刻和位置。
    const gfx::Point doubleClickSize = m_windowHost->DoubleClickSize();
    const float doubleClickReach =
        static_cast<float>(std::max(doubleClickSize.x, doubleClickSize.y)) *
        0.5f / std::max(m_view.zoom, 0.05f);
    const uint64_t now = m_windowHost->TickCount();
    const bool doubleClick =
        m_shapeEditPressTick != 0 &&
        now - m_shapeEditPressTick <= static_cast<uint64_t>(m_windowHost->DoubleClickTime()) &&
        DistanceSquared(m_shapeEditPressX, m_shapeEditPressY, documentX, documentY) <=
            doubleClickReach * doubleClickReach;
    m_shapeEditPressTick = doubleClick ? 0 : now;
    m_shapeEditPressX = documentX;
    m_shapeEditPressY = documentY;

    // 选中对象的端点优先：按在控制点上就是改几何，而不是整体平移。
    const int selected = SelectedShapeIndex();
    if (selected >= 0)
    {
        const app::VectorShape& shape = layer.shapes[static_cast<size_t>(selected)];
        const float handleReach = 7.0f / std::max(m_view.zoom, 0.05f);
        const float handleLimit = handleReach * handleReach;
        if (shape.tool == kToolCurve)
        {
            // 曲线节点：锚点优先于切线，切线与锚点重合时按锚点算。
            for (int point = 0; point < static_cast<int>(shape.points.size()); ++point)
            {
                const app::VectorShape::CurvePoint& node =
                    shape.points[static_cast<size_t>(point)];
                if (DistanceSquared(node.x, node.y, documentX, documentY) <= handleLimit)
                {
                    m_shapeEditSelectedPoint = point;
                    StartShapeEditDrag(active, selected, false, false, documentX, documentY,
                                       point, 0);
                    return;
                }
            }
            for (int point = 0; point < static_cast<int>(shape.points.size()); ++point)
            {
                const app::VectorShape::CurvePoint& node =
                    shape.points[static_cast<size_t>(point)];
                if (DistanceSquared(node.handleX, node.handleY, documentX, documentY) <=
                    handleLimit)
                {
                    m_shapeEditSelectedPoint = point;
                    StartShapeEditDrag(active, selected, false, false, documentX, documentY,
                                       point, 1);
                    return;
                }
                const float inX = 2.0f * node.x - node.handleX;
                const float inY = 2.0f * node.y - node.handleY;
                if (DistanceSquared(inX, inY, documentX, documentY) <= handleLimit)
                {
                    m_shapeEditSelectedPoint = point;
                    StartShapeEditDrag(active, selected, false, false, documentX, documentY,
                                       point, 2);
                    return;
                }
            }
            // 双击路径：在最近处插一个节点，几何基本不变，接着还能拖它。
            if (doubleClick && ShapePathHit(shape, documentX, documentY,
                                            ShapeHitReach(shape, m_view.zoom)) &&
                InsertCurveNodeAt(selected, documentX, documentY))
            {
                return;
            }
        }
        else if (shape.tool == kToolPolyline)
        {
            // 折线顶点直接可按；双击某段插入一个顶点，几何保持不动。
            for (int point = 0; point < static_cast<int>(shape.points.size()); ++point)
            {
                const app::VectorShape::CurvePoint& node =
                    shape.points[static_cast<size_t>(point)];
                if (DistanceSquared(node.x, node.y, documentX, documentY) <= handleLimit)
                {
                    m_shapeEditSelectedPoint = point;
                    StartShapeEditDrag(active, selected, false, false, documentX, documentY,
                                       point, 0);
                    return;
                }
            }
            if (doubleClick && ShapePathHit(shape, documentX, documentY,
                                            ShapeHitReach(shape, m_view.zoom)) &&
                InsertPolylineNodeAt(selected, documentX, documentY))
            {
                return;
            }
        }
        else
        {
            const float startDistance =
                DistanceSquared(shape.startX, shape.startY, documentX, documentY);
            const float endDistance =
                DistanceSquared(shape.endX, shape.endY, documentX, documentY);
            if (std::min(startDistance, endDistance) <= handleLimit)
            {
                // 离哪端近就拖哪端：拖 start 的一端，end 保持不动。
                StartShapeEditDrag(active, selected, false, endDistance <= startDistance,
                                   documentX, documentY);
                return;
            }
        }
    }

    // 再按路径自上而下命中：点中即选中，按住拖动就是整体平移。
    for (int index = static_cast<int>(layer.shapes.size()) - 1; index >= 0; --index)
    {
        const app::VectorShape& shape = layer.shapes[static_cast<size_t>(index)];
        if (ShapePathHit(shape, documentX, documentY, ShapeHitReach(shape, m_view.zoom)))
        {
            m_shapeEditSelected = index;
            m_shapeEditSelectedLayer = layer.id;
            m_shapeEditSelectedShape = shape;
            m_shapeEditSelectedPoint = -1;
            // 第一次选中时属性面板多出「形状」分节，需要重建布局登记控件。
            if (!hadSection)
            {
                BuildLayout();
            }
            StartShapeEditDrag(active, index, true, false, documentX, documentY);
            return;
        }
    }
    ClearShapeSelection();
    if (hadSection)
    {
        BuildLayout();
    }
    Invalidate();
}

// 拖动会话归 ShapeEditTool：这里只把按下时命中的目标交给它，
// 之后每帧的几何改写、脏区重画与结算都在工具里。
void Application::StartShapeEditDrag(int layerIndex, int shapeIndex, bool movingWhole,
                                     bool grabEnd, float documentX, float documentY,
                                     int grabPoint, int grabPart)
{
    ToolContext context(*this);
    ShapeEdit().Start(context, layerIndex, shapeIndex, movingWhole, grabEnd, documentX,
                      documentY, grabPoint, grabPart);
}

void Application::UpdateShapeEditAt(float documentX, float documentY, bool constrain)
{
    ToolContext context(*this);
    ShapeEdit().Drag(context, documentX, documentY, constrain);
}

void Application::EndShapeEdit()
{
    ToolContext context(*this);
    ShapeEdit().Release(context);
}

void Application::CancelShapeEdit()
{
    ToolContext context(*this);
    ShapeEdit().Cancel(context);
}

void Application::SettleShapeHistory(const paint::BitmapLayer& backup, uint32_t layerId,
                                     bool hasBounds, int left, int top, int right, int bottom,
                                     std::wstring label)
{
    paint::BitmapLayer* pixels = LayerPixels(LayerIndexOfId(layerId));
    if (pixels != nullptr && hasBounds)
    {
        PixelPatch patch;
        patch.layerId = layerId;
        patch.left = std::clamp(left, 0, pixels->Width());
        patch.top = std::clamp(top, 0, pixels->Height());
        patch.right = std::clamp(right, 0, pixels->Width());
        patch.bottom = std::clamp(bottom, 0, pixels->Height());
        if (patch.right > patch.left && patch.bottom > patch.top)
        {
            patch.before = backup.ReadArea(patch.left, patch.top, patch.right, patch.bottom);
            patch.after = pixels->ReadArea(patch.left, patch.top, patch.right, patch.bottom);
            if (!patch.before.empty() && patch.before != patch.after)
            {
                std::vector<PixelPatch> patches;
                patches.push_back(std::move(patch));
                RecordHistory(std::move(patches), std::move(label));
                return;
            }
        }
    }
    // 选区把改动完全裁掉时像素没变，几何/参数本身仍要能撤销。
    RecordHistory(std::move(label));
}

bool Application::InsertCurveNodeAt(int shapeIndex, float documentX, float documentY)
{
    const int layerIndex = LayerIndexOfId(m_shapeEditSelectedLayer);
    if (layerIndex < 0 || shapeIndex < 0)
    {
        return false;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(layerIndex)];
    const size_t index = static_cast<size_t>(shapeIndex);
    if (layer.kind != app::LayerKind::Vector || layer.pixels == nullptr ||
        index >= layer.shapes.size())
    {
        return false;
    }
    app::VectorShape& shape = layer.shapes[index];
    if (shape.tool != kToolCurve || shape.points.size() < 2)
    {
        return false;
    }

    // 沿每段曲线采样，找离按下处最近的一段和段内参数。
    constexpr int kSteps = 32;
    size_t bestSegment = 0;
    float bestT = 0.5f;
    float bestDistance = std::numeric_limits<float>::max();
    for (size_t segment = 0; segment + 1 < shape.points.size(); ++segment)
    {
        const app::VectorShape::CurvePoint& from = shape.points[segment];
        const app::VectorShape::CurvePoint& to = shape.points[segment + 1];
        const float control2X = 2.0f * to.x - to.handleX;
        const float control2Y = 2.0f * to.y - to.handleY;
        for (int step = 0; step <= kSteps; ++step)
        {
            const float t = static_cast<float>(step) / kSteps;
            const float mt = 1.0f - t;
            const float x = mt * mt * mt * from.x + 3.0f * mt * mt * t * from.handleX +
                            3.0f * mt * t * t * control2X + t * t * t * to.x;
            const float y = mt * mt * mt * from.y + 3.0f * mt * mt * t * from.handleY +
                            3.0f * mt * t * t * control2Y + t * t * t * to.y;
            const float distance = DistanceSquared(x, y, documentX, documentY);
            if (distance < bestDistance)
            {
                bestDistance = distance;
                bestSegment = segment;
                bestT = t;
            }
        }
    }

    // de Casteljau 细分：新节点的出切线直接取右半段的起点切线，
    // 节点只存一条切线（另一条按镜像算），左半段在 t=0.5 时精确、其余位置近似。
    const app::VectorShape::CurvePoint& from = shape.points[bestSegment];
    const app::VectorShape::CurvePoint& to = shape.points[bestSegment + 1];
    const float control2X = 2.0f * to.x - to.handleX;
    const float control2Y = 2.0f * to.y - to.handleY;
    const float mt = 1.0f - bestT;
    const float ax = mt * from.x + bestT * from.handleX;
    const float ay = mt * from.y + bestT * from.handleY;
    const float bx = mt * from.handleX + bestT * control2X;
    const float by = mt * from.handleY + bestT * control2Y;
    const float cx = mt * control2X + bestT * to.x;
    const float cy = mt * control2Y + bestT * to.y;
    const float dx = mt * ax + bestT * bx;
    const float dy = mt * ay + bestT * by;
    const float ex = mt * bx + bestT * cx;
    const float ey = mt * by + bestT * cy;
    app::VectorShape::CurvePoint node;
    node.x = mt * dx + bestT * ex;
    node.y = mt * dy + bestT * ey;
    node.handleX = ex;
    node.handleY = ey;

    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->CopyFrom(*layer.pixels))
    {
        SLG_LOG_WARN("curve node insert backup failed");
        return false;
    }
    bool hasBounds = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);
    shape.points.insert(shape.points.begin() + static_cast<std::ptrdiff_t>(bestSegment) + 1,
                        node);
    m_shapeEditSelectedPoint = static_cast<int>(bestSegment) + 1;
    m_shapeEditSelectedShape = shape;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);
    RebuildVectorLayerPixels(layer);
    SettleShapeHistory(*backup, layer.id, hasBounds, left, top, right, bottom, L"插入节点");
    SLG_LOG_INFO("curve node inserted: layer {} shape {} node {}/{} at ({:.2f}, {:.2f})",
                layer.id, shapeIndex, m_shapeEditSelectedPoint, shape.points.size(),
                static_cast<double>(node.x), static_cast<double>(node.y));
    Invalidate();
    return true;
}

bool Application::DeleteCurveNodeAt(int shapeIndex, int pointIndex)
{
    const int layerIndex = LayerIndexOfId(m_shapeEditSelectedLayer);
    if (layerIndex < 0 || shapeIndex < 0)
    {
        return false;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(layerIndex)];
    const size_t index = static_cast<size_t>(shapeIndex);
    if (layer.kind != app::LayerKind::Vector || layer.pixels == nullptr ||
        index >= layer.shapes.size())
    {
        return false;
    }
    app::VectorShape& shape = layer.shapes[index];
    if (shape.tool != kToolCurve || shape.points.size() <= 2)
    {
        return false;
    }
    // 首尾节点决定起终点，删掉会让整条曲线收短，留着并提示按整对象删。
    if (pointIndex <= 0 || pointIndex >= static_cast<int>(shape.points.size()) - 1)
    {
        return false;
    }
    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->CopyFrom(*layer.pixels))
    {
        SLG_LOG_WARN("curve node delete backup failed");
        return false;
    }
    bool hasBounds = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);
    shape.points.erase(shape.points.begin() + pointIndex);
    // 下标留着：撤销把节点放回来时高亮还落在它身上；重做后指向末尾锚点。
    if (m_shapeEditSelectedPoint > static_cast<int>(shape.points.size()) - 1)
    {
        m_shapeEditSelectedPoint = static_cast<int>(shape.points.size()) - 1;
    }
    m_shapeEditSelectedShape = shape;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);
    RebuildVectorLayerPixels(layer);
    SettleShapeHistory(*backup, layer.id, hasBounds, left, top, right, bottom, L"删除节点");
    SLG_LOG_INFO("curve node deleted: layer {} shape {} node {} ({} left)", layer.id, shapeIndex,
                pointIndex, shape.points.size());
    Invalidate();
    return true;
}

bool Application::InsertPolylineNodeAt(int shapeIndex, float documentX, float documentY)
{
    const int layerIndex = LayerIndexOfId(m_shapeEditSelectedLayer);
    if (layerIndex < 0 || shapeIndex < 0)
    {
        return false;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(layerIndex)];
    const size_t index = static_cast<size_t>(shapeIndex);
    if (layer.kind != app::LayerKind::Vector || layer.pixels == nullptr ||
        index >= layer.shapes.size())
    {
        return false;
    }
    app::VectorShape& shape = layer.shapes[index];
    if (shape.tool != kToolPolyline || shape.points.size() < 2)
    {
        return false;
    }

    // 逐段找离按下处最近的位置；闭合多边形多检查一条末顶点回连首顶点的边。
    const size_t pointCount = shape.points.size();
    const size_t segmentCount = pointCount - 1 + (shape.closed ? 1 : 0);
    size_t bestSegment = 0;
    float bestX = shape.points.front().x;
    float bestY = shape.points.front().y;
    float bestDistance = std::numeric_limits<float>::max();
    for (size_t segment = 0; segment < segmentCount; ++segment)
    {
        const app::VectorShape::CurvePoint& from = shape.points[segment];
        const app::VectorShape::CurvePoint& to = shape.points[(segment + 1) % pointCount];
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float lengthSquared = dx * dx + dy * dy;
        float t = 0.0f;
        if (lengthSquared > 1e-6f)
        {
            t = std::clamp(((documentX - from.x) * dx + (documentY - from.y) * dy) /
                               lengthSquared,
                           0.0f, 1.0f);
        }
        const float x = from.x + dx * t;
        const float y = from.y + dy * t;
        const float distance = DistanceSquared(x, y, documentX, documentY);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestSegment = segment;
            bestX = x;
            bestY = y;
        }
    }

    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->CopyFrom(*layer.pixels))
    {
        SLG_LOG_WARN("polyline node insert backup failed");
        return false;
    }
    bool hasBounds = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);

    app::VectorShape::CurvePoint node;
    node.x = bestX;
    node.y = bestY;
    node.handleX = bestX;
    node.handleY = bestY;
    const size_t insertIndex = bestSegment + 1;
    shape.points.insert(shape.points.begin() + static_cast<std::ptrdiff_t>(insertIndex),
                        node);
    shape.startX = shape.points.front().x;
    shape.startY = shape.points.front().y;
    shape.endX = shape.points.back().x;
    shape.endY = shape.points.back().y;
    m_shapeEditSelectedPoint = static_cast<int>(insertIndex);
    m_shapeEditSelectedShape = shape;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);
    RebuildVectorLayerPixels(layer);
    SettleShapeHistory(*backup, layer.id, hasBounds, left, top, right, bottom, L"插入节点");
    SLG_LOG_INFO("polyline node inserted: layer {} shape {} node {}/{} at ({:.2f}, {:.2f})",
                layer.id, shapeIndex, m_shapeEditSelectedPoint, shape.points.size(),
                static_cast<double>(node.x), static_cast<double>(node.y));
    Invalidate();
    return true;
}

bool Application::DeletePolylineNodeAt(int shapeIndex, int pointIndex)
{
    const int layerIndex = LayerIndexOfId(m_shapeEditSelectedLayer);
    if (layerIndex < 0 || shapeIndex < 0)
    {
        return false;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(layerIndex)];
    const size_t index = static_cast<size_t>(shapeIndex);
    if (layer.kind != app::LayerKind::Vector || layer.pixels == nullptr ||
        index >= layer.shapes.size())
    {
        return false;
    }
    app::VectorShape& shape = layer.shapes[index];
    if (shape.tool != kToolPolyline || shape.points.size() <= 2 || pointIndex < 0 ||
        pointIndex >= static_cast<int>(shape.points.size()))
    {
        return false;
    }
    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->CopyFrom(*layer.pixels))
    {
        SLG_LOG_WARN("polyline node delete backup failed");
        return false;
    }
    bool hasBounds = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);
    shape.points.erase(shape.points.begin() + pointIndex);
    // 顶点不足三个时闭合边退化成重复线段，自动退回开放折线。
    if (shape.closed && shape.points.size() < 3)
    {
        shape.closed = false;
    }
    shape.startX = shape.points.front().x;
    shape.startY = shape.points.front().y;
    shape.endX = shape.points.back().x;
    shape.endY = shape.points.back().y;
    // 下标留着：撤销把节点放回来时高亮还落在它身上；重做后指向末尾顶点。
    if (m_shapeEditSelectedPoint > static_cast<int>(shape.points.size()) - 1)
    {
        m_shapeEditSelectedPoint = static_cast<int>(shape.points.size()) - 1;
    }
    m_shapeEditSelectedShape = shape;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);
    RebuildVectorLayerPixels(layer);
    SettleShapeHistory(*backup, layer.id, hasBounds, left, top, right, bottom, L"删除节点");
    SLG_LOG_INFO("polyline node deleted: layer {} shape {} node {} ({} left)", layer.id,
                shapeIndex, pointIndex, shape.points.size());
    Invalidate();
    return true;
}

// 属性面板的四个滑杆共用一套收尾：按下备份、拖动即时重画、松手记一步。
// 会话状态（哪条形状、初始参数、累计范围、备份）全在 ShapeEditTool 里，
// 宿主这里只负责把"选中的是哪一条"翻成图层下标交给它。
void Application::BeginShapePropertyEdit()
{
    const int selected = SelectedShapeIndex();
    const int layerIndex = selected >= 0 ? LayerIndexOfId(m_shapeEditSelectedLayer) : -1;
    ToolContext context(*this);
    ShapeEdit().BeginProperty(context, layerIndex, selected);
}

void Application::UpdateShapeSizeDrag(float position)
{
    ToolContext context(*this);
    ShapeEdit().SetProperty(context, ShapeEditTool::Property::Size, position);
}

void Application::UpdateShapeSmoothDrag(float position)
{
    ToolContext context(*this);
    ShapeEdit().SetProperty(context, ShapeEditTool::Property::Smooth, position);
}

void Application::UpdateShapeCornerDrag(float position)
{
    ToolContext context(*this);
    ShapeEdit().SetProperty(context, ShapeEditTool::Property::Corner, position);
}

void Application::UpdateShapeThicknessDrag(float position)
{
    ToolContext context(*this);
    ShapeEdit().SetProperty(context, ShapeEditTool::Property::Thickness, position);
}

void Application::EndShapePropertyEdit()
{
    ToolContext context(*this);
    ShapeEdit().EndProperty(context);
}

// 滑杆位置 → 描边参数：笔刷大小、形状粗细、圆角与挤出厚度共用这三条换算。
// 放在宿主而不是工具里，是因为侧栏控件、快捷键步进与属性面板都要用同一份量程。
// 笔刷大小这一条按工具取端点：二值笔只有 1~10px，其余工具走全范围。
float Application::StrokeRadiusForTool(int tool, float position) noexcept
{
    const BrushRadiusRange range = BrushRadiusRangeFor(tool);
    const float unit = kBrushSizeCurve.ToValue(std::clamp(position, 0.0f, 1.0f));
    return range.min + unit * (range.max - range.min);
}

float Application::StrokeRadiusAt(float position) noexcept
{
    // 描边类工具（含形状）一律按全量程换算，与画笔共用同一条曲线。
    return StrokeRadiusForTool(kToolBrush, position);
}

float Application::CornerRadiusAt(float position) noexcept
{
    // 圆角按整像素显示：滑杆位置线性映射到 0..kMaxCornerRadius。
    return std::round(std::clamp(position, 0.0f, 1.0f) * kMaxCornerRadius);
}

float Application::ThicknessAt(float position) noexcept
{
    // 厚度同样按整像素显示。
    return std::round(std::clamp(position, 0.0f, 1.0f) * kMaxShapeThickness);
}

void Application::ApplyShapeColor()
{
    const int selected = SelectedShapeIndex();
    const int layerIndex = selected >= 0 ? LayerIndexOfId(m_shapeEditSelectedLayer) : -1;
    if (layerIndex < 0)
    {
        return;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(layerIndex)];
    if (layer.kind != app::LayerKind::Vector || layer.pixels == nullptr ||
        static_cast<size_t>(selected) >= layer.shapes.size())
    {
        return;
    }
    app::VectorShape& shape = layer.shapes[static_cast<size_t>(selected)];
    const gfx::Color color = m_state.brushColor;
    if (shape.brush.color.r == color.r && shape.brush.color.g == color.g &&
        shape.brush.color.b == color.b && shape.brush.color.a == color.a)
    {
        return;
    }
    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->CopyFrom(*layer.pixels))
    {
        SLG_LOG_WARN("shape color backup failed: change skipped");
        return;
    }
    bool hasBounds = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);
    shape.brush.color = color;
    m_shapeEditSelectedShape = shape;
    RebuildVectorLayerPixels(layer);
    SettleShapeHistory(*backup, layer.id, hasBounds, left, top, right, bottom, L"描边颜色");
    SLG_LOG_INFO("shape color applied: layer {} shape {}", layer.id, selected);
    Invalidate();
}

void Application::DeleteSelectedShape()
{
    const int selected = SelectedShapeIndex();
    const int layerIndex = selected >= 0 ? LayerIndexOfId(m_shapeEditSelectedLayer) : -1;
    if (layerIndex < 0)
    {
        return;
    }
    app::LayerItem& layer = m_document.Layers()[static_cast<size_t>(layerIndex)];
    if (layer.kind != app::LayerKind::Vector || layer.pixels == nullptr ||
        static_cast<size_t>(selected) >= layer.shapes.size())
    {
        return;
    }
    const app::VectorShape& shape = layer.shapes[static_cast<size_t>(selected)];
    // 选中曲线节点时 Delete 只删这个节点；首尾节点或只剩两点时不动整条。
    if (shape.tool == kToolCurve && m_shapeEditSelectedPoint >= 0)
    {
        if (!DeleteCurveNodeAt(selected, m_shapeEditSelectedPoint))
        {
            SLG_LOG_INFO("curve node delete skipped: node {} of {}", m_shapeEditSelectedPoint,
                        shape.points.size());
        }
        return;
    }
    if (shape.tool == kToolPolyline && m_shapeEditSelectedPoint >= 0)
    {
        if (!DeletePolylineNodeAt(selected, m_shapeEditSelectedPoint))
        {
            SLG_LOG_INFO("polyline node delete skipped: node {} of {}",
                        m_shapeEditSelectedPoint, shape.points.size());
        }
        return;
    }
    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->CopyFrom(*layer.pixels))
    {
        SLG_LOG_WARN("shape delete backup failed: delete skipped");
        return;
    }
    bool hasBounds = false;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    UnionShapeBounds(shape, m_document.Width(), m_document.Height(), hasBounds, left, top, right,
                     bottom);
    const uint32_t layerId = layer.id;
    layer.shapes.erase(layer.shapes.begin() + selected);
    RebuildVectorLayerPixels(layer);
    ClearShapeSelection();
    SettleShapeHistory(*backup, layerId, hasBounds, left, top, right, bottom, L"删除形状");
    SLG_LOG_INFO("shape deleted: layer {} shape {} ({} left)", layerId, selected,
                layer.shapes.size());
    // 没有选中对象了，「形状」分节随之消失。
    BuildLayout();
    Invalidate();
}

void Application::DrawShapeEditOverlay()
{
    if (m_state.activeTool != kToolShapeEdit)
    {
        return;
    }
    const int selected = SelectedShapeIndex();
    if (selected < 0)
    {
        return;
    }
    const int active =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    const app::VectorShape& shape =
        m_document.Layers()[static_cast<size_t>(active)].shapes[static_cast<size_t>(selected)];

    // 选中形状沿路径铺一圈蚂蚁线，和新建时的预览区分开。
    Path2D path;
    BuildShapePath(shape, path);
    ForEachPathSegment(path,
                       [&](const PathPoint& from, const PathPoint& to)
                       {
                           float x0 = 0.0f;
                           float y0 = 0.0f;
                           float x1 = 0.0f;
                           float y1 = 0.0f;
                           m_view.DocumentToScreen(from.x, from.y, m_document.Width(),
                                                   m_document.Height(), x0, y0);
                           m_view.DocumentToScreen(to.x, to.y, m_document.Width(), m_document.Height(),
                                                   x1, y1);
                           DrawGuideLine(x0, y0, x1, y1);
                           DrawGuideDashedLine(x0, y0, x1, y1);
                       });

    // 端点控制点：黑色底襯托在深浅像素上都看得清，内芯用主题强调色。
    const float half = 4.0f * m_uiHost.DpiScale();
    const auto drawSquare = [this](float docX, float docY, float size, gfx::Color fill)
    {
        float x = 0.0f;
        float y = 0.0f;
        m_view.DocumentToScreen(docX, docY, m_document.Width(), m_document.Height(), x, y);
        m_uiHost.Renderer().FillRect({ x - size - 1.0f, y - size - 1.0f, x + size + 1.0f, y + size + 1.0f },
                      { 0.0f, 0.0f, 0.0f, 0.7f });
        m_uiHost.Renderer().FillRect({ x - size, y - size, x + size, y + size }, fill);
    };
    if (shape.tool == kToolCurve)
    {
        // 曲线：每个节点画锚点方块，切线端点用小圆点，连线标出弯向。
        const auto drawTangent = [this](float x0, float y0, float x1, float y1)
        {
            float sx0 = 0.0f;
            float sy0 = 0.0f;
            float sx1 = 0.0f;
            float sy1 = 0.0f;
            m_view.DocumentToScreen(x0, y0, m_document.Width(), m_document.Height(), sx0, sy0);
            m_view.DocumentToScreen(x1, y1, m_document.Width(), m_document.Height(), sx1, sy1);
            DrawGuideLine(sx0, sy0, sx1, sy1);
        };
        const float dot = 2.5f * m_uiHost.DpiScale();
        for (const app::VectorShape::CurvePoint& node : shape.points)
        {
            const float inX = 2.0f * node.x - node.handleX;
            const float inY = 2.0f * node.y - node.handleY;
            const float outLength =
                std::abs(node.handleX - node.x) + std::abs(node.handleY - node.y);
            const float inLength = std::abs(inX - node.x) + std::abs(inY - node.y);
            if (outLength > 0.001f)
            {
                drawTangent(node.x, node.y, node.handleX, node.handleY);
                drawSquare(node.handleX, node.handleY, dot, { 1.0f, 1.0f, 1.0f, 0.9f });
            }
            if (inLength > 0.001f)
            {
                drawTangent(node.x, node.y, inX, inY);
                drawSquare(inX, inY, dot, { 1.0f, 1.0f, 1.0f, 0.9f });
            }
        }
        for (int point = 0; point < static_cast<int>(shape.points.size()); ++point)
        {
            const app::VectorShape::CurvePoint& node = shape.points[static_cast<size_t>(point)];
            // 选中的节点画大一号，提示 Delete 会删掉它。
            drawSquare(node.x, node.y, point == m_shapeEditSelectedPoint ? half + 2.0f : half,
                       m_uiHost.ThemeRef().accent);
        }
        return;
    }
    if (shape.tool == kToolPolyline)
    {
        for (int point = 0; point < static_cast<int>(shape.points.size()); ++point)
        {
            const app::VectorShape::CurvePoint& node = shape.points[static_cast<size_t>(point)];
            // 选中的顶点画大一号，提示 Delete 会删掉它。
            drawSquare(node.x, node.y, point == m_shapeEditSelectedPoint ? half + 2.0f : half,
                       m_uiHost.ThemeRef().accent);
        }
        return;
    }
    drawSquare(shape.startX, shape.startY, half, m_uiHost.ThemeRef().accent);
    drawSquare(shape.endX, shape.endY, half, m_uiHost.ThemeRef().accent);
}

void Application::DrawShapeOverlay()
{
    if (!Shape().Busy())
    {
        return;
    }
    const ShapeTool& shape = Shape();
    Path2D path;
    BuildShapeOutline(shape.ToolId(), shape.StartX(), shape.StartY(), shape.CurrentX(),
                      shape.CurrentY(), shape.Constrain(), {}, path);
    ForEachPathSegment(path,
                       [&](const PathPoint& from, const PathPoint& to)
                       {
                           float x0 = 0.0f;
                           float y0 = 0.0f;
                           float x1 = 0.0f;
                           float y1 = 0.0f;
                           m_view.DocumentToScreen(from.x, from.y, m_document.Width(),
                                                   m_document.Height(), x0, y0);
                           m_view.DocumentToScreen(to.x, to.y, m_document.Width(), m_document.Height(),
                                                   x1, y1);
                           DrawGuideLine(x0, y0, x1, y1);
                           DrawGuideDashedLine(x0, y0, x1, y1);
                       });
}

void Application::DrawCurveOverlay()
{
    const CurveTool& curve = Curve();
    const std::vector<app::VectorShape::CurvePoint>& points = curve.Points();
    if (points.empty())
    {
        return;
    }
    Path2D path;
    BuildShapeOutline(kToolCurve, points.front().x, points.front().y,
                      points.back().x, points.back().y, false, points, path,
                      m_state.curveSmoothness);
    ForEachPathSegment(path,
                       [&](const PathPoint& from, const PathPoint& to)
                       {
                           float x0 = 0.0f;
                           float y0 = 0.0f;
                           float x1 = 0.0f;
                           float y1 = 0.0f;
                           m_view.DocumentToScreen(from.x, from.y, m_document.Width(),
                                                   m_document.Height(), x0, y0);
                           m_view.DocumentToScreen(to.x, to.y, m_document.Width(), m_document.Height(),
                                                   x1, y1);
                           DrawGuideLine(x0, y0, x1, y1);
                           DrawGuideDashedLine(x0, y0, x1, y1);
                       });

    // 已放置的锚点：黑底 + 强调色方块，和形状编辑的控制点一致。
    const float half = 3.0f * m_uiHost.DpiScale();
    for (const app::VectorShape::CurvePoint& point : points)
    {
        float x = 0.0f;
        float y = 0.0f;
        m_view.DocumentToScreen(point.x, point.y, m_document.Width(), m_document.Height(), x, y);
        m_uiHost.Renderer().FillRect({ x - half - 1.0f, y - half - 1.0f, x + half + 1.0f, y + half + 1.0f },
                      { 0.0f, 0.0f, 0.0f, 0.7f });
        m_uiHost.Renderer().FillRect({ x - half, y - half, x + half, y + half }, m_uiHost.ThemeRef().accent);
    }
    // 正在拖动的切线端点：白色小框标出弯向哪边。
    if (curve.HandleDragging())
    {
        float x = 0.0f;
        float y = 0.0f;
        m_view.DocumentToScreen(points.back().handleX, points.back().handleY,
                                m_document.Width(), m_document.Height(), x, y);
        m_uiHost.Renderer().FillRect({ x - half, y - half, x + half, y + half }, { 1.0f, 1.0f, 1.0f, 0.85f });
    }
}

void Application::DrawPolylineOverlay()
{
    const PolylineTool& polyline = Polyline();
    const std::vector<app::VectorShape::CurvePoint>& points = polyline.Points();
    if (points.empty())
    {
        return;
    }
    const auto drawSegment = [this](const app::VectorShape::CurvePoint& from,
                                    const app::VectorShape::CurvePoint& to)
    {
        float x0 = 0.0f;
        float y0 = 0.0f;
        float x1 = 0.0f;
        float y1 = 0.0f;
        m_view.DocumentToScreen(from.x, from.y, m_document.Width(), m_document.Height(), x0, y0);
        m_view.DocumentToScreen(to.x, to.y, m_document.Width(), m_document.Height(), x1, y1);
        DrawGuideLine(x0, y0, x1, y1);
        DrawGuideDashedLine(x0, y0, x1, y1);
    };
    // 已放下的直边，再补一段从末顶点到光标的橡皮筋。
    for (size_t index = 1; index < points.size(); ++index)
    {
        drawSegment(points[index - 1], points[index]);
    }
    app::VectorShape::CurvePoint cursor;
    cursor.x = polyline.CursorX();
    cursor.y = polyline.CursorY();
    cursor.handleX = polyline.CursorX();
    cursor.handleY = polyline.CursorY();
    drawSegment(points.back(), cursor);

    // 顶点方块：首顶点在可以闭合时画大一号，提示点它能围成多边形。
    const float half = 3.0f * m_uiHost.DpiScale();
    for (size_t index = 0; index < points.size(); ++index)
    {
        const app::VectorShape::CurvePoint& point = points[index];
        const bool closeTarget = index == 0 && points.size() >= 3;
        const float size = closeTarget ? half + 1.5f : half;
        float x = 0.0f;
        float y = 0.0f;
        m_view.DocumentToScreen(point.x, point.y, m_document.Width(), m_document.Height(), x, y);
        m_uiHost.Renderer().FillRect(
            { x - size - 1.0f, y - size - 1.0f, x + size + 1.0f, y + size + 1.0f },
            { 0.0f, 0.0f, 0.0f, 0.7f });
        m_uiHost.Renderer().FillRect({ x - size, y - size, x + size, y + size }, m_uiHost.ThemeRef().accent);
    }
}

} // namespace app
