#include "app/Tool.h"

#include "app/Application.h"
#include "app/Document.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace app
{

// 工具的能力面就这一份：改动应用内部结构时，只需要让下面这些转发继续成立。

ToolContext::ToolContext(Application& app) noexcept
    : m_app(app),
      m_shift(app.m_windowHost->Modifiers().shift),
      m_alt(app.m_windowHost->Modifiers().alt)
{
}

Document& ToolContext::Doc()
{
    return m_app.m_document;
}

const Document& ToolContext::Doc() const
{
    return m_app.m_document;
}

int ToolContext::ActiveLayer() const
{
    return m_app.m_document.ActiveLayer();
}

bool ToolContext::LayerLocked(int index) const
{
    return m_app.LayerEffectivelyLocked(index);
}

bool ToolContext::LayerVisible(int index) const
{
    return m_app.LayerEffectivelyVisible(index);
}

void ToolContext::FlattenText(int index)
{
    m_app.FlattenTextLayer(index);
}

paint::BitmapLayer* ToolContext::WritableLayerPixels()
{
    return m_app.EnsureActiveLayerPixels();
}

uint32_t ToolContext::ActiveLayerId() const
{
    const int active = m_app.m_document.ActiveLayer();
    const auto& layers = m_app.m_document.Layers();
    if (active < 0 || active >= static_cast<int>(layers.size()))
    {
        return 0;
    }
    return layers[static_cast<size_t>(active)].id;
}

void ToolContext::BakeVectorLayer(int index)
{
    m_app.BakeVectorLayer(index);
}

std::shared_ptr<paint::BitmapLayer> ToolContext::BackupLayerPixels()
{
    paint::BitmapLayer* pixels = m_app.ActiveLayerPixels();
    if (pixels == nullptr)
    {
        return nullptr;
    }
    auto backup = std::make_shared<paint::BitmapLayer>();
    if (!backup->CopyFrom(*pixels))
    {
        return nullptr;
    }
    return backup;
}

paint::BitmapLayer* ToolContext::LayerPixelsById(uint32_t layerId)
{
    return m_app.LayerPixels(m_app.LayerIndexOfId(layerId));
}

void ToolContext::RecordPixelRegion(uint32_t layerId, int left, int top, int right, int bottom,
                                    const paint::BitmapLayer& backup, std::wstring label)
{
    paint::BitmapLayer* pixels = LayerPixelsById(layerId);
    if (pixels == nullptr)
    {
        return;
    }
    app::PixelPatch patch;
    patch.layerId = layerId;
    patch.left = std::clamp(left, 0, pixels->Width());
    patch.top = std::clamp(top, 0, pixels->Height());
    patch.right = std::clamp(right, 0, pixels->Width());
    patch.bottom = std::clamp(bottom, 0, pixels->Height());
    if (patch.right <= patch.left || patch.bottom <= patch.top)
    {
        return;
    }
    patch.before = backup.ReadArea(patch.left, patch.top, patch.right, patch.bottom);
    patch.after = pixels->ReadArea(patch.left, patch.top, patch.right, patch.bottom);
    // 区域内与备份相同（例如拖动长度为零、颜色全透明）时不留空步。
    if (patch.before.empty() || patch.before == patch.after)
    {
        return;
    }
    std::vector<app::PixelPatch> patches;
    patches.push_back(std::move(patch));
    m_app.RecordHistory(std::move(patches), std::move(label));
}

int ToolContext::LayerIndexById(uint32_t layerId) const
{
    return m_app.LayerIndexOfId(layerId);
}

void ToolContext::RebuildVectorLayer(int layerIndex, int left, int top, int right, int bottom)
{
    auto& layers = Doc().Layers();
    if (layerIndex < 0 || layerIndex >= static_cast<int>(layers.size()))
    {
        return;
    }
    m_app.RebuildVectorLayerPixelsIn(layers[static_cast<size_t>(layerIndex)], left, top, right,
                                     bottom);
}

void ToolContext::NoteShapeGeometry(const VectorShape& shape)
{
    m_app.m_shapeEditSelectedShape = shape;
}

void ToolContext::DropShapeSelection()
{
    m_app.ClearShapeSelection();
}

void ToolContext::RecordShapeEdit(uint32_t layerId, const paint::BitmapLayer& backup,
                                  bool hasBounds, int left, int top, int right, int bottom,
                                  std::wstring label)
{
    m_app.SettleShapeHistory(backup, layerId, hasBounds, left, top, right, bottom,
                             std::move(label));
}

void ToolContext::SelectByColorAt(float documentX, float documentY, bool add, bool subtract)
{
    m_app.SelectByColorAt(documentX, documentY, add, subtract);
}

bool ToolContext::FillRegionAt(float documentX, float documentY)
{
    return m_app.FillRegionAt(documentX, documentY);
}

void ToolContext::BeginTextEditAt(float documentX, float documentY)
{
    m_app.BeginTextEditAt(documentX, documentY);
}

void ToolContext::BeginStroke(float documentX, float documentY)
{
    m_app.BeginStrokeAt(documentX, documentY);
}

void ToolContext::BeginColorSampling(float documentX, float documentY)
{
    // 取色本身按屏幕坐标采样；工具只有文档坐标，先按当前视图换算回去。
    float screenX = 0.0f;
    float screenY = 0.0f;
    m_app.m_view.DocumentToScreen(documentX, documentY, m_app.m_document.Width(),
                                  m_app.m_document.Height(), screenX, screenY);
    m_app.BeginToolSession(ToolSession::Sampling);
    m_app.PickCanvasColorAt(static_cast<int>(std::lround(screenX)),
                            static_cast<int>(std::lround(screenY)));
}

void ToolContext::BeginSelection(float documentX, float documentY, bool add, bool subtract)
{
    m_app.BeginSelectionAt(documentX, documentY, add, subtract);
}

void ToolContext::BeginShapeEdit(float documentX, float documentY, bool constrain)
{
    m_app.BeginShapeEditAt(documentX, documentY, constrain);
}

uint64_t ToolContext::TickCount() const
{
    return m_app.m_windowHost->TickCount();
}

uint32_t ToolContext::DoubleClickTime() const
{
    return m_app.m_windowHost->DoubleClickTime();
}

gfx::Point ToolContext::DoubleClickSize() const
{
    return m_app.m_windowHost->DoubleClickSize();
}

float ToolContext::Zoom() const
{
    return m_app.m_view.zoom;
}

const paint::Brush& ToolContext::Brush() const
{
    return m_app.m_brush;
}

gfx::Color ToolContext::BrushColor() const
{
    return m_app.m_state.brushColor;
}

bool ToolContext::GradientRadial() const
{
    return m_app.m_state.gradientRadial;
}

std::shared_ptr<paint::SelectionMask> ToolContext::Selection() const
{
    return m_app.m_selection;
}

float ToolContext::CurveSmoothness() const
{
    return m_app.m_state.curveSmoothness;
}

float ToolContext::StrokeRadiusAt(float position) const
{
    return Application::StrokeRadiusAt(position);
}

float ToolContext::CornerRadiusAt(float position) const
{
    return Application::CornerRadiusAt(position);
}

float ToolContext::ThicknessAt(float position) const
{
    return Application::ThicknessAt(position);
}

void ToolContext::CommitShape(uint32_t layerId, const VectorShape& shape, std::wstring label)
{
    m_app.CommitShapeStroke(layerId, shape, std::move(label));
}

void ToolContext::Redraw()
{
    m_app.Invalidate();
}

} // namespace app
