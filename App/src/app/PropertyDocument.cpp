#include "app/PropertyDocument.h"

#include "app/AppMetrics.h"
#include "app/EditorState.h"
#include "app/Tools.h"
#include "app/WidgetIds.h"

#include <utility>
#include <vector>

namespace app
{

// 槽位号同时是 sliderValues/sliderPositions 的下标，也是面板能画几行的依据：
// 滑块数超过面板容量时，多出来的行会被下面的容量检查悄悄丢掉，不留任何提示。
static_assert(kSliderCount <= ui::kPropertySliderRows, "滑块槽位数超出属性面板行容量");

ui::PropertyDocument BuildPropertyDocument(const PropertyDocumentContext& context)
{
    const auto sliderRow = [](ui::WidgetId id, const wchar_t* label, std::wstring value,
                              float position)
    {
        ui::PropertyRow row;
        row.kind = ui::PropertyRowKind::Slider;
        row.id = id;
        row.label = label;
        row.value = std::move(value);
        row.position = position;
        return row;
    };
    const auto comboRow = [](ui::WidgetId id, const wchar_t* label, std::wstring value,
                             bool open)
    {
        ui::PropertyRow row;
        row.kind = ui::PropertyRowKind::Combo;
        row.id = id;
        row.label = label;
        row.value = std::move(value);
        row.open = open;
        return row;
    };
    const auto checkRow = [](ui::WidgetId id, const wchar_t* label, bool checked,
                             float inset = 2.0f)
    {
        ui::PropertyRow row;
        row.kind = ui::PropertyRowKind::Check;
        row.id = id;
        row.label = label;
        row.checked = checked;
        row.inset = inset;
        return row;
    };
    const auto colorRow = [](ui::WidgetId id, const wchar_t* label, gfx::Color color)
    {
        ui::PropertyRow row;
        row.kind = ui::PropertyRowKind::Color;
        row.id = id;
        row.label = label;
        row.color = color;
        row.inset = 2.0f;
        return row;
    };

    const EditorText& runtime = *context.runtime;
    ui::PropertyDocument document;

    // 笔刷分节：只列当前工具真正用到的参数。行由工具表给（槽位），
    // 槽位到文案/数值的对应在这里解析，面板不需要知道"槽位"这回事。
    const BrushRowList brushRows = BrushRowsForTool(context.activeTool);
    if (brushRows.count > 0)
    {
        ui::PropertySection section;
        section.title = ToolSectionTitleForTool(context.activeTool);
        section.headerId = app::widget::kSectionBrush;
        section.expanded = context.brushSectionExpanded;
        // 第一节不额外留白：标题条下面紧接第一行。
        section.gapBefore = 0.0f;
        // 曲线工具的折线化平滑度排在最前：落笔前不用滚动就能看到。
        if (brushRows.curveSmooth)
        {
            section.rows.push_back(sliderRow(app::widget::kSliderCurveSmooth,
                                             app::kShapeSmoothLabel, runtime.curveSmoothValue,
                                             runtime.curveSmoothPosition));
        }
        // 数值与位置由 UpdateRuntimeText 一帧算一次。行本身照工具表给足：
        // 数值还没算出来时先画空行，命中表也不会因为"这一帧没值"而缺一块。
        const size_t valueCount = runtime.sliderValues.size();
        const size_t positionCount = runtime.sliderPositions.size();
        for (int index = 0; index < brushRows.count; ++index)
        {
            const int slot = brushRows.slots != nullptr ? brushRows.slots[index] : index;
            if (slot < 0 || slot >= ui::kPropertySliderRows)
            {
                continue;
            }
            const size_t key = static_cast<size_t>(slot);
            section.rows.push_back(
                sliderRow(app::widget::kSliderBase + static_cast<ui::WidgetId>(slot),
                          app::kSliderLabels[slot],
                          key < valueCount ? runtime.sliderValues[key] : std::wstring{},
                          key < positionCount ? runtime.sliderPositions[key] : 0.0f));
        }
        if (!section.rows.empty())
        {
            document.push_back(std::move(section));
        }
    }

    // 形状分节紧跟笔刷：选中对象后这是最常调的参数。曲线多一行平滑度，
    // 矩形与折线多一行圆角半径，所有形状都带挤出厚度与颜色。
    if (context.hasSelectedShape)
    {
        ui::PropertySection section;
        section.title = app::kShapeSectionTitle;
        section.headerId = app::widget::kSectionShape;
        section.expanded = context.shapeSectionExpanded;
        section.rows.push_back(sliderRow(app::widget::kSliderShapeSize, app::kShapeSizeLabel,
                                         runtime.shapeSizeValue, runtime.shapeSizePosition));
        if (context.shapeIsCurve)
        {
            section.rows.push_back(sliderRow(app::widget::kSliderShapeSmooth,
                                             app::kShapeSmoothLabel, runtime.shapeSmoothValue,
                                             runtime.shapeSmoothPosition));
        }
        if (context.shapeHasCorners)
        {
            section.rows.push_back(sliderRow(app::widget::kSliderShapeCorner,
                                             app::kShapeCornerLabel, runtime.shapeCornerValue,
                                             runtime.shapeCornerPosition));
        }
        section.rows.push_back(sliderRow(app::widget::kSliderShapeThickness,
                                         app::kShapeThicknessLabel, runtime.shapeThicknessValue,
                                         runtime.shapeThicknessPosition));
        section.rows.push_back(
            colorRow(app::widget::kShapeColorRow, app::kColorLabel, runtime.shapeColor));
        document.push_back(std::move(section));
    }

    // 图层面板那一份永远在：混合模式、不透明度、网格。混合模式是真正会弹列表的下拉，
    // 所以它带着展开状态；网格只在这一节里出现，不跟视图菜单抢同一个 id。
    {
        ui::PropertySection section;
        section.title = app::kLayerSectionTitle;
        section.headerId = app::widget::kSectionLayer;
        section.expanded = context.layerSectionExpanded;
        section.rows.push_back(
            comboRow(app::widget::kComboBlend, app::kBlendLabel, context.blendMode,
                     context.blendOpen));
        section.rows.push_back(sliderRow(app::widget::kSliderLayerOpacity, app::kOpacityLabel,
                                         runtime.layerOpacityValue,
                                         runtime.layerOpacityPosition));
        section.rows.push_back(
            checkRow(app::widget::kCheckGrid, app::kGridLabel, context.showGrid));
        document.push_back(std::move(section));
    }

    // 文字分节：字号、字体、对齐，粗体与斜体并排一行。
    if (context.activeTool == app::kToolText)
    {
        ui::PropertySection section;
        section.title = app::kTextSectionTitle;
        section.headerId = app::widget::kSectionText;
        section.expanded = context.textSectionExpanded;
        section.rows.push_back(sliderRow(app::widget::kSliderTextSize, app::kTextSizeLabel,
                                         runtime.textSizeValue, runtime.textSizePosition));
        section.rows.push_back(comboRow(app::widget::kTextFontRow, app::kTextFontLabel,
                                        runtime.textFontValue, false));
        section.rows.push_back(comboRow(app::widget::kTextAlignRow, app::kTextAlignLabel,
                                        runtime.textAlignValue, false));
        ui::PropertyRow toggles =
            checkRow(app::widget::kCheckTextBold, app::kTextBoldLabel, context.textBold);
        toggles.secondId = app::widget::kCheckTextItalic;
        toggles.secondLabel = app::kTextItalicLabel;
        toggles.secondChecked = context.textItalic;
        section.rows.push_back(std::move(toggles));
        document.push_back(std::move(section));
    }

    // 渐变分节只有一行：径向开关。
    if (context.activeTool == app::kToolGradient)
    {
        ui::PropertySection section;
        section.title = app::kGradientSectionTitle;
        section.headerId = app::widget::kSectionGradient;
        section.expanded = context.gradientSectionExpanded;
        section.rows.push_back(checkRow(app::widget::kCheckGradientRadial,
                                        app::kGradientRadialLabel, context.gradientRadial,
                                        0.0f));
        document.push_back(std::move(section));
    }
    return document;
}

} // namespace app
