#include "app/Application.h"

#include <algorithm>

namespace app
{

// 属性面板滑杆域：命中与坐标换算在 PropertiesPanel 里完成，这里只按控件 id
// 把落值写进状态，并在拖动起止处前后一致地处理缓存与历史。
void Application::OnSliderBegin(ui::WidgetId id)
{
    // 形状属性拖动前先备份缓存，松手时才有旧像素可比对。
    if (id == app::widget::kSliderShapeSize || id == app::widget::kSliderShapeSmooth ||
        id == app::widget::kSliderShapeCorner || id == app::widget::kSliderShapeThickness)
    {
        BeginShapePropertyEdit();
    }
}

void Application::OnSliderEdit(ui::WidgetId id, float position)
{
    // 面板已经把坐标夹进 [0,1]；这里再夹一次是防边界，控件算错不该污染编辑状态。
    const float t = std::clamp(position, 0.0f, 1.0f);

    if (id == app::widget::kSliderLayerOpacity)
    {
        // 只改当前层；拖动过程中不记历史，松手时统一记一步。
        if (!m_document.Layers().empty())
        {
            const size_t activeIndex = static_cast<size_t>(
                std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1));
            m_document.Layers()[activeIndex].opacity = t;
        }
        Invalidate();
        return;
    }

    if (id == app::widget::kSliderTextSize)
    {
        // 字号拖到哪，正在编辑的文字层就按哪重排；提交时才记历史。
        m_state.textSize = app::TextSizeFromPosition(t);
        ApplyTextToolSettingsToEdit();
        Invalidate();
        return;
    }

    if (id == app::widget::kSliderShapeSize)
    {
        // 选中形状的描边粗细：拖动中即重绘像素，松手时统一记一步历史。
        UpdateShapeSizeDrag(t);
        return;
    }

    if (id == app::widget::kSliderShapeSmooth)
    {
        // 曲线的折线化平滑度：同样即时重画缓存，松手记一步。
        UpdateShapeSmoothDrag(t);
        return;
    }

    if (id == app::widget::kSliderShapeCorner)
    {
        // 矩形/折线的圆角半径：即时重画缓存，松手记一步。
        UpdateShapeCornerDrag(t);
        return;
    }

    if (id == app::widget::kSliderShapeThickness)
    {
        // 2D 挤出厚度：即时重画缓存，松手记一步。
        UpdateShapeThicknessDrag(t);
        return;
    }

    if (id == app::widget::kSliderCurveSmooth)
    {
        // 落笔前的预设值：只记在工具状态里，之后新建的曲线带上它。
        m_state.curveSmoothness = t;
        Invalidate();
        return;
    }

    const int index = static_cast<int>(id - app::widget::kSliderBase);
    if (index < 0 || index >= app::kSliderCount)
    {
        return;
    }
    switch (index)
    {
    case 0:
        m_state.SizeSlot() = t;
        break;
    case 1:
        m_state.brushOpacity = t;
        break;
    case 2:
        m_state.HardnessSlot() = t;
        break;
    case 3:
        m_state.brushPressureSize = t;
        break;
    case 4:
        m_state.brushPressureOpacity = t;
        break;
    case 5:
        m_state.brushPressureCurve = t;
        break;
    case 6:
        m_state.brushStabilizer = t;
        break;
    case 7:
        m_state.brushTipTexture = t;
        break;
    case 8:
        m_state.brushPaperTexture = t;
        break;
    case 9:
        m_state.brushMixing = t;
        break;
    case 10:
        m_state.brushDilution = t;
        break;
    case 11:
        m_state.brushColorExtend = t;
        break;
    case 12:
        m_state.fillTolerance = t;
        break;
    case app::kSliderSlotSpacing:
        // 位置映射到 1%~100%：滑杆左端不是 0，间距为 0 会让短线切出无穷多个落点。
        // 与硬度一样按工具写进各自的那份，喷枪调过的不影响画笔。
        m_state.SpacingSlot() = app::BrushSpacingFromPosition(t);
        break;
    default:
        m_state.brushStabilizer = t;
        break;
    }
    ApplyBrushSettings();
    Invalidate();
}

void Application::OnSliderEnd(ui::WidgetId id, bool cancelled)
{
    // 形状属性（粗细、平滑度、圆角、挤出厚度）在整段拖动里只记一步，且要带像素补丁；
    // 捕获被抢走时同样收尾，免得留下一段无法撤销的改动。
    if (id == app::widget::kSliderShapeSize || id == app::widget::kSliderShapeSmooth ||
        id == app::widget::kSliderShapeCorner || id == app::widget::kSliderShapeThickness)
    {
        EndShapePropertyEdit();
        return;
    }
    // 图层不透明度是一步可撤销的改动，正常抬起时记一次；被抢走时按原来的语义不记。
    if (id == app::widget::kSliderLayerOpacity && !cancelled)
    {
        RecordHistory(L"图层不透明度");
    }
}

} // namespace app
