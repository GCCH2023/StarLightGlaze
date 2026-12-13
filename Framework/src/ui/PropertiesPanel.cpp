#include "ui/PropertiesPanel.h"

#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/LayoutMetrics.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <algorithm>
#include <string_view>
#include <utility>
#include <vector>

namespace ui
{
namespace
{

// 属性面板的行高。这些尺寸属于本面板的内容排布，控件层不再假设；
// 控件自身的尺寸仍取自 ui::layout，保证绘制与命中用同一份几何。
constexpr float kPropertyRowHeight = 46.0f;
constexpr float kBlendRowHeight = 36.0f;
constexpr float kGridRowHeight = 30.0f;

float RowHeight(PropertyRowKind kind) noexcept
{
    switch (kind)
    {
    case PropertyRowKind::Combo:
        return kBlendRowHeight;
    case PropertyRowKind::Check:
    case PropertyRowKind::Color:
        return kGridRowHeight;
    case PropertyRowKind::Slider:
    default:
        return kPropertyRowHeight;
    }
}

bool IsSliderRow(PropertyRowKind kind) noexcept
{
    return kind == PropertyRowKind::Slider;
}

} // namespace

const PropertyRow* FindPropertyRow(const PropertyDocument& document, WidgetId id)
{
    for (const PropertySection& section : document)
    {
        for (const PropertyRow& row : section.rows)
        {
            if (row.id == id || row.secondId == id)
            {
                return &row;
            }
        }
    }
    return nullptr;
}

const PropertyRowLayout* PropertyLayout::Find(WidgetId id) const
{
    for (const PropertyRowLayout& row : rows)
    {
        if (row.id == id)
        {
            return &row;
        }
    }
    return nullptr;
}

gfx::Rect PropertyLayout::Bounds(WidgetId id) const
{
    const PropertyRowLayout* row = Find(id);
    return row != nullptr ? row->bounds : gfx::Rect{};
}

PropertyLayout MeasurePropertyLayout(const gfx::Rect& panel, float scale,
                                     const Theme& theme, const PropertyDocument& document)
{
    PropertyLayout out;
    if (panel.IsEmpty() || scale <= 0.0f)
    {
        return out;
    }

    const float padding = layout::kSidePadding * scale;
    const float barWidth = theme.scrollbarWidth * scale;
    const float barGap = theme.scrollbarGap * scale;
    out.header = TitleRect(panel, scale);
    // 先按"要滚动"预留右侧窄列，算出内容总高后再决定这条列是否真的需要。
    out.viewport = { panel.left, out.header.bottom,
                     panel.right - padding - barWidth - barGap, panel.bottom - padding };
    if (out.viewport.IsEmpty())
    {
        return out;
    }

    const float contentLeft = panel.left + padding;

    // 分节标题只用于几何与折叠状态，文字在绘制阶段按文档顺序取。
    // 分节容器不管内容是什么，只有高度和间距：加行、删行都不用动这里。
    std::vector<SectionStack::Item> sections;
    sections.reserve(document.size());
    for (const PropertySection& section : document)
    {
        float contentHeight = 0.0f;
        for (const PropertyRow& row : section.rows)
        {
            contentHeight += (RowHeight(row.kind) + row.inset) * scale;
        }
        sections.push_back({ std::wstring{}, contentHeight, section.expanded,
                             section.gapBefore });
    }
    out.sections.SetItems(std::move(sections));
    // 分节标题与内容行同宽：右侧让出的那条窄列属于滚动条，折叠按钮不该跑到它下面。
    const float sectionsTop = out.header.bottom + 4.0f * scale;
    float bottom = out.sections.Layout(out.viewport.left, out.viewport.right, sectionsTop, scale);
    out.contentHeight = bottom - out.viewport.top + 8.0f * scale;

    if (out.contentHeight <= out.viewport.Height())
    {
        // 内容一屏放得下：把窄列还给内容并重排。行高与总高都不依赖宽度，
        // 因此只需再排一次分节标题，不用迭代。
        out.viewport.right = panel.right - padding;
        bottom = out.sections.Layout(out.viewport.left, out.viewport.right, sectionsTop, scale);
    }
    else
    {
        out.track = { panel.right - padding - barWidth, out.viewport.top, panel.right - padding,
                      out.viewport.bottom };
    }

    const float rowRight = out.viewport.right;

    // 行按文档顺序自上而下排；折叠的分节不产生行，序号也不会在前面的节上留洞。
    for (size_t sectionIndex = 0; sectionIndex < document.size(); ++sectionIndex)
    {
        const PropertySection& section = document[sectionIndex];
        if (!section.expanded || section.rows.empty())
        {
            continue;
        }
        float top = out.sections.ContentBounds(static_cast<int>(sectionIndex)).top;
        for (size_t rowIndex = 0; rowIndex < section.rows.size(); ++rowIndex)
        {
            const PropertyRow& row = section.rows[rowIndex];
            const float inset = row.inset * scale;
            const float height = RowHeight(row.kind) * scale;
            out.rows.push_back({ row.id,
                                 row.kind,
                                 gfx::Rect{ contentLeft, top + inset, rowRight, top + inset + height },
                                 sectionIndex, rowIndex });
            top += height + inset;
        }
    }

    out.contentHeight = bottom - out.viewport.top + 8.0f * scale;
    return out;
}

void PropertiesPanel::SetDocument(PropertyDocument document)
{
    m_document = std::move(document);
}

PropertyLayout PropertiesPanel::MeasureRows(const gfx::Rect& panel, float scale,
                                            const Theme& theme) const
{
    return MeasurePropertyLayout(panel, scale, theme, m_document);
}

PanelFrame PropertiesPanel::Measure(const gfx::Rect& panel, float scale,
                                        const Theme& theme) const
{
    const PropertyLayout lay = MeasureRows(panel, scale, theme);
    return MakeFrame(lay.header, lay.viewport, lay.track, lay.contentHeight);
}

void PropertiesPanel::BuildHits(const gfx::Rect& panel, float scale, const Theme& theme,
                                std::vector<PanelHit>& out) const
{
    const PropertyLayout lay = MeasureRows(panel, scale, theme);
    // 先按绘制顺序收一遍：分节标题条、行、并排的第二个开关。
    struct Item
    {
        gfx::Rect bounds;
        WidgetId id = kNoWidget;
        bool slider = false;
    };
    std::vector<Item> items;
    items.reserve(m_document.size() + lay.rows.size() * 2);
    for (size_t index = 0; index < m_document.size(); ++index)
    {
        const PropertySection& section = m_document[index];
        if (section.headerId == kNoWidget)
        {
            continue;
        }
        items.push_back(
            { lay.sections.HeaderBounds(static_cast<int>(index)), section.headerId, false });
    }
    for (const PropertyRowLayout& layout : lay.rows)
    {
        if (layout.id == kNoWidget || layout.bounds.IsEmpty())
        {
            continue;
        }
        const PropertyRow& row = m_document[layout.section].rows[layout.row];
        items.push_back({ layout.bounds, layout.id, IsSliderRow(row.kind) });
        if (row.secondId != kNoWidget)
        {
            // 并排的第二个开关占右半行：几何公式与绘制阶段共用一份。
            const float middle = (layout.bounds.left + layout.bounds.right) * 0.5f;
            const float gap = 4.0f * scale;
            items.push_back({ { middle + gap * 0.5f, layout.bounds.top, layout.bounds.right,
                                layout.bounds.bottom },
                              row.secondId, false });
        }
    }

    // 滑杆以外的内容各自一个点击控件：按下归控件，抬手时只交出 id。
    // 滑杆是拖动，同样归控件，改值仍由面板按轨道换算。
    size_t clicks = 0;
    size_t sliders = 0;
    for (const Item& item : items)
    {
        if (item.slider)
        {
            ++sliders;
        }
        else
        {
            ++clicks;
        }
    }
    m_clickWidgets.resize(clicks);
    m_clickIds.resize(clicks);
    for (size_t index = 0; index < clicks; ++index)
    {
        m_clickWidgets[index].SetClick([this, index]()
        {
            if (m_click != nullptr && index < m_clickIds.size())
            {
                m_click(m_clickContext, m_clickIds[index]);
            }
        });
    }
    m_sliderWidgets.resize(sliders);
    m_sliderIds.resize(sliders);
    for (size_t index = 0; index < sliders; ++index)
    {
        m_sliderWidgets[index].SetCallbacks(
            [this, index](float x, float y) { return BeginSliderAt(index, x, y); },
            [this](float x, float y) { ApplySliderPoint(x); },
            [this](bool cancelled) { FinishSlider(cancelled); });
    }

    out.clear();
    size_t clickIndex = 0;
    size_t sliderIndex = 0;
    for (const Item& item : items)
    {
        if (item.slider)
        {
            // 命中矩形是未滚动的绝对坐标，与 PointerInput 的内容坐标是同一套。
            PressableWidget& widget = m_sliderWidgets[sliderIndex];
            m_sliderIds[sliderIndex] = item.id;
            widget.SetId(item.id);
            widget.SetBounds(item.bounds);
            out.push_back({ item.bounds, item.id, &widget });
            ++sliderIndex;
            continue;
        }
        ClickWidget& widget = m_clickWidgets[clickIndex];
        m_clickIds[clickIndex] = item.id;
        widget.SetId(item.id);
        widget.SetBounds(item.bounds);
        out.push_back({ item.bounds, item.id, &widget });
        ++clickIndex;
    }
    m_scale = scale;
    // 滚动条不进命中表，由框架按 PanelFrame::track 单独认领。
}

bool PropertiesPanel::BeginSliderAt(size_t index, float x, float y) const
{
    (void)y;
    if (index >= m_sliderWidgets.size() || index >= m_sliderIds.size())
    {
        return false;
    }
    m_dragSlider = m_sliderIds[index];
    m_dragTrack = layout::SliderTrack(m_sliderWidgets[index].Bounds(), m_scale);
    m_dragPosition = -1.0f;
    if (m_sliderCallbacks.begin != nullptr)
    {
        m_sliderCallbacks.begin(m_sliderCallbacks.context, m_dragSlider);
    }
    // 按下的那一下就要生效：点轨道上的某一点就是选那个值。
    ApplySliderPoint(x);
    return true;
}

bool PropertiesPanel::Activate(WidgetId id)
{
    for (size_t index = 0; index < m_clickWidgets.size() && index < m_clickIds.size(); ++index)
    {
        if (m_clickIds[index] == id)
        {
            return m_clickWidgets[index].Activate();
        }
    }
    return false;
}

bool PropertiesPanel::ApplySliderPoint(float x) const
{
    if (m_dragSlider == kNoWidget || m_sliderCallbacks.edit == nullptr)
    {
        return false;
    }
    // 拖出轨道外照样算：夹到 [0,1] 就是端点值。
    const float position =
        std::clamp((x - m_dragTrack.left) / std::max(m_dragTrack.Width(), 1.0f), 0.0f, 1.0f);
    if (position == m_dragPosition)
    {
        return false;
    }
    m_dragPosition = position;
    m_sliderCallbacks.edit(m_sliderCallbacks.context, m_dragSlider, position);
    return true;
}

void PropertiesPanel::FinishSlider(bool cancelled) const
{
    if (m_dragSlider == kNoWidget)
    {
        return;
    }
    const WidgetId id = m_dragSlider;
    m_dragSlider = kNoWidget;
    m_dragPosition = -1.0f;
    if (m_sliderCallbacks.end != nullptr)
    {
        m_sliderCallbacks.end(m_sliderCallbacks.context, id, cancelled);
    }
}

void PropertiesPanel::Draw(const PanelPaint& paint) const
{
    const PropertyLayout lay = MeasureRows(paint.panel, paint.scale, paint.theme);
    if (lay.viewport.IsEmpty())
    {
        return;
    }

    const UiState& state = paint.state;

    const float scroll = Scroll().Offset();
    const auto shifted = [scroll](const gfx::Rect& row) {
        return gfx::Rect{ row.left, row.top - scroll, row.right, row.bottom - scroll };
    };

    // 分节标题与内容行共用同一个视口：滚动条占用的右列不参与内容绘制，
    // 两者的裁剪边界一致，展开/折叠按钮不会被滚动条压住。
    paint.renderer.PushClip(lay.viewport);
    for (size_t index = 0; index < m_document.size(); ++index)
    {
        const PropertySection& section = m_document[index];
        if (section.headerId == kNoWidget)
        {
            continue;
        }
        DrawSectionHeader(paint.renderer, paint.text,
                              shifted(lay.sections.HeaderBounds(static_cast<int>(index))),
                              section.title, section.expanded, state.IsHovered(section.headerId),
                              state.IsPressed(section.headerId),
                              state.IsFocused(section.headerId), paint.scale, paint.theme);
    }
    paint.renderer.PopClip();

    paint.renderer.PushClip(lay.viewport);
    for (const PropertyRowLayout& layout : lay.rows)
    {
        const PropertyRow& row = m_document[layout.section].rows[layout.row];
        const gfx::Rect bounds = shifted(layout.bounds);
        switch (row.kind)
        {
        case PropertyRowKind::Slider:
        {
            Slider slider(row.id, bounds, row.label);
            slider.SetValue(row.value, row.position);
            slider.Draw(paint.renderer, paint.text, state, paint.theme, paint.scale);
            break;
        }
        case PropertyRowKind::Combo:
            DrawComboBox(paint.renderer, paint.text, bounds, row.label, row.value,
                             state.IsHovered(row.id), state.IsPressed(row.id), row.open,
                             state.IsFocused(row.id), paint.scale, paint.theme);
            break;
        case PropertyRowKind::Check:
        {
            if (row.secondId == kNoWidget)
            {
                CheckBox box(row.id, bounds, row.label);
                box.SetChecked(row.checked);
                box.Draw(paint.renderer, paint.text, state, paint.theme, paint.scale);
                break;
            }
            // 并排的两个开关各占半行；分割点与命中表共用同一个公式。
            const float middle = (bounds.left + bounds.right) * 0.5f;
            const float gap = 4.0f * paint.scale;
            CheckBox first(row.id, { bounds.left, bounds.top, middle - gap * 0.5f,
                                         bounds.bottom },
                               row.label);
            first.SetChecked(row.checked);
            first.Draw(paint.renderer, paint.text, state, paint.theme, paint.scale);
            CheckBox second(row.secondId, { middle + gap * 0.5f, bounds.top, bounds.right,
                                                bounds.bottom },
                                row.secondLabel);
            second.SetChecked(row.secondChecked);
            second.Draw(paint.renderer, paint.text, state, paint.theme, paint.scale);
            break;
        }
        case PropertyRowKind::Color:
            DrawColorSwatch(paint.renderer, paint.text, bounds, row.label, row.color,
                                state.IsHovered(row.id), state.IsFocused(row.id), paint.scale,
                                paint.theme);
            break;
        }
    }
    paint.renderer.PopClip();

    DrawScrollbar(paint.renderer, state, paint.theme);
}

} // namespace ui
