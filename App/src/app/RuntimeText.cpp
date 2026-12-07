#include "app/RuntimeText.h"

#include "app/AppMetrics.h"
#include "app/ApplicationInternal.h"
#include "app/Tools.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace app
{

void UpdateRuntimeText(const RuntimeTextContext& context, EditorText& out)
{
    const EditorState& state = context.state;
    const Document& document = context.document;

    // 状态栏左段：当前工具与当前图层。
    const int toolIndex = std::clamp(state.activeTool, 0, app::kToolCount - 1);
    out.layerOpacityValue.clear();
    out.layerOpacityPosition = 1.0f;
    if (context.hasDocument && !document.Layers().empty())
    {
        const size_t layerIndex = static_cast<size_t>(
            std::clamp(document.ActiveLayer(), 0,
                       static_cast<int>(document.Layers().size()) - 1));
        const app::LayerItem& active = document.Layers()[layerIndex];

        // 图层行跟着当前层走：不透明度直接读当前值，混合模式由宿主同步回下拉框。
        out.layerOpacityValue =
            std::format(L"{:.0f}%", static_cast<double>(active.opacity) * 100.0);
        out.layerOpacityPosition = active.opacity;
    }

    // 文字工具分节：字号滑杆与字体/对齐当前值。
    out.textSizeValue = std::format(L"{:.0f} px", static_cast<double>(state.textSize));
    out.textSizePosition = app::TextSizeToPosition(state.textSize);
    out.textFontValue = state.textFamily;
    out.textAlignValue = app::kTextAlignNames[std::clamp(state.textAlign, 0, 2)];

    // 曲线工具笔刷节末尾的平滑度预设行。
    out.curveSmoothValue =
        std::format(L"{:.0f}%", static_cast<double>(state.curveSmoothness) * 100.0);
    out.curveSmoothPosition = state.curveSmoothness;

    // 形状编辑分节：选中对象的描边粗细、曲线平滑度与颜色；没有选中时留空。
    out.shapeSizeValue.clear();
    out.shapeSizePosition = 0.0f;
    out.shapeSmoothValue.clear();
    out.shapeSmoothPosition = 0.5f;
    out.shapeCornerValue.clear();
    out.shapeCornerPosition = 0.0f;
    out.shapeThicknessValue.clear();
    out.shapeThicknessPosition = 0.0f;
    out.shapeColor = {};
    const int activeLayer =
        document.Layers().empty()
            ? -1
            : std::clamp(document.ActiveLayer(), 0,
                         static_cast<int>(document.Layers().size()) - 1);
    const int shapeIndex = context.selectedShapeIndex;
    const app::LayerItem* activeLayerItem =
        activeLayer >= 0 ? &document.Layers()[static_cast<size_t>(activeLayer)] : nullptr;
    if (context.hasDocument && shapeIndex >= 0 && activeLayerItem != nullptr &&
        static_cast<size_t>(shapeIndex) < activeLayerItem->shapes.size())
    {
        const app::VectorShape& shape =
            activeLayerItem->shapes[static_cast<size_t>(shapeIndex)];
        // 描边粗细与画笔大小同一口径：按直径显示，与画布上的直径读数一致。
        out.shapeSizeValue = std::format(L"{} px", std::lround(shape.brush.radius * 2.0f));
        const float unit = std::clamp(
            (shape.brush.radius - context.minBrushRadius) /
                (context.maxBrushRadius - context.minBrushRadius), 0.0f,
            1.0f);
        out.shapeSizePosition = kBrushSizeCurve.ToPosition(unit);
        out.shapeColor = shape.brush.color;
        if (shape.tool == kToolCurve)
        {
            out.shapeSmoothValue =
                std::format(L"{:.0f}%", static_cast<double>(shape.smoothness) * 100.0);
            out.shapeSmoothPosition = shape.smoothness;
        }
        if (shape.tool == kToolRect || shape.tool == kToolPolyline)
        {
            out.shapeCornerValue =
                std::format(L"{:.0f} px", static_cast<double>(shape.cornerRadius));
            out.shapeCornerPosition =
                std::clamp(shape.cornerRadius / context.maxCornerRadius, 0.0f, 1.0f);
        }
        out.shapeThicknessValue =
            std::format(L"{:.0f} px", static_cast<double>(shape.thickness));
        out.shapeThicknessPosition =
            std::clamp(shape.thickness / context.maxShapeThickness, 0.0f, 1.0f);
    }

    // 状态栏是文档级信息：空白工作区一律留空；上面的工具参数不依赖文档，照常派生。
    out.statusLeft.clear();
    out.statusRight.clear();
    out.statusCursor.clear();
    if (context.hasDocument)
    {
        const std::wstring_view layerName = document.Layers().empty()
                                                ? std::wstring_view(app::kLayerFallbackName)
                                                : std::wstring_view(context.activeLayerName);
        out.statusLeft = std::format(L"{}  ·  {}  ·  {}", document.Name(),
                                     app::kToolTitles[toolIndex], layerName);
        if (state.activeTool == app::kToolText)
        {
            out.statusLeft += std::format(L"  ·  {} {:.0f}px", state.textFamily,
                                          static_cast<double>(state.textSize));
        }
        // 曲线收尾前给出已放下的锚点数，提示还能继续点。
        if (state.activeTool == app::kToolCurve && context.curveBusy)
        {
            out.statusLeft += std::format(L"  ·  锚点 {}", context.curvePoints);
        }
        // 折线收尾前给出已放下的顶点数，点回首顶点即可闭合。
        if (state.activeTool == app::kToolPolyline && context.polylineBusy)
        {
            out.statusLeft += std::format(L"  ·  顶点 {}", context.polylinePoints);
        }
        if (context.selection != nullptr)
        {
            const gfx::Rect& bounds = context.selection->Bounds();
            out.statusLeft +=
                std::format(L"  ·  选区 {:.0f}×{:.0f}", bounds.Width(), bounds.Height());
        }

        // 状态栏右段：缩放、画布尺寸、打印分辨率、色彩空间。
        const std::wstring resolutionUnit = document.ResolutionUnit() == 0 ? L"ppi" : L"ppcm";
        out.statusRight = std::format(L"{}  ·  {} × {}  ·  {} {}  ·  sRGB",
                                      ui::FormatZoom(state.zoom), document.Width(),
                                      document.Height(), document.Resolution(), resolutionUnit);

        // 指针在画布上时补一段文档坐标；离开画布或落在画布外就清空。
        if (context.cursorOnCanvas && context.view.IsReady())
        {
            float docX = 0.0f;
            float docY = 0.0f;
            context.view.ScreenToDocument(static_cast<float>(context.cursorX),
                                          static_cast<float>(context.cursorY), document.Width(),
                                          document.Height(), docX, docY);
            if (docX >= 0.0f && docY >= 0.0f && docX < static_cast<float>(document.Width()) &&
                docY < static_cast<float>(document.Height()))
            {
                out.statusCursor =
                    std::format(L"X {}  Y {}", static_cast<int>(docX), static_cast<int>(docY));
            }
        }
    }

    // 属性面板滑块：顺序与 app::kSliderLabels 一致。
    // 画笔大小按直径显示：与圆环直径、拖动读数同一口径，避免面板与 HUD 差 2 倍。
    out.sliderValues = {
        std::format(L"{} px", std::lround(state.brushRadius * 2.0f)),
        std::format(L"{:.0f}%", static_cast<double>(state.brushOpacity) * 100.0),
        std::format(L"{:.0f}%", static_cast<double>(state.HardnessSlot()) * 100.0),
        std::format(L"{:.0f}%", static_cast<double>(state.brushPressureSize) * 100.0),
        std::format(L"{:.0f}%", static_cast<double>(state.brushPressureOpacity) * 100.0),
        std::format(L"×{:.2f}", static_cast<double>(context.brush.pressureCurve)),
        std::format(L"{:.0f}", static_cast<double>(context.stabilizerLevel)),
        std::format(L"{:.0f}%", static_cast<double>(context.brush.tipTexture) * 100.0),
        std::format(L"{:.0f}%", static_cast<double>(context.brush.paperTexture) * 100.0),
        std::format(L"{:.0f}%", static_cast<double>(context.brush.mixing) * 100.0),
        std::format(L"{:.0f}%", static_cast<double>(context.brush.dilution) * 100.0),
        std::format(L"{:.0f}%", static_cast<double>(context.brush.colorExtend) * 100.0),
        std::format(L"{:.0f}%", static_cast<double>(state.fillTolerance) * 100.0),
        std::format(L"{:.0f}%", static_cast<double>(context.brush.spacing) * 100.0),
    };
    out.sliderPositions = {
        state.SizeSlot(),
        state.brushOpacity,
        state.HardnessSlot(),
        state.brushPressureSize,
        state.brushPressureOpacity,
        state.brushPressureCurve,
        state.brushStabilizer,
        state.brushTipTexture,
        state.brushPaperTexture,
        state.brushMixing,
        state.brushDilution,
        state.brushColorExtend,
        state.fillTolerance,
        BrushSpacingToPosition(state.SpacingSlot()),
    };
}

} // namespace app
