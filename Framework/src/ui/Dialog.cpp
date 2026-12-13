#include "ui/Dialog.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/Key.h"
#include "ui/TextEdit.h"
#include "ui/TextField.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>

namespace ui
{
namespace
{
    constexpr float kMinWidth = 380.0f;
    constexpr float kWindowMargin = 32.0f;
    constexpr float kHeaderHeight = 46.0f;
    constexpr float kPadding = 20.0f;
    constexpr float kContentTopGap = 18.0f;
    constexpr float kLineGap = 6.0f;
    constexpr float kContentBottomGap = 24.0f;
    constexpr float kButtonHeight = 32.0f;
    constexpr float kButtonMinWidth = 84.0f;
    constexpr float kButtonPadding = 18.0f;
    constexpr float kButtonGap = 8.0f;
    constexpr float kBottomPadding = 20.0f;
    constexpr float kRadius = 8.0f;
    constexpr float kFormGap = 16.0f;
    constexpr float kFieldHeight = 30.0f;
    constexpr float kFieldGap = 10.0f;
    constexpr float kLabelGap = 12.0f;
    constexpr float kFieldMinWidth = 140.0f;
    constexpr float kTrailingGap = 8.0f;
    constexpr float kTrailingWidth = 88.0f;
    // 滑块行的数值输入框宽度；其余空间留给滑块。
    constexpr float kSliderEditWidth = 64.0f;
    // 分页页签：高度、与正文/表单的间距，以及单个页签的内边距。
    constexpr float kPageTabHeight = 26.0f;
    constexpr float kPageTabGap = 10.0f;
    constexpr float kPageTabPadding = 12.0f;
    constexpr float kPageTabItemGap = 4.0f;

    gfx::Rect Expand(const gfx::Rect& rect, float margin)
    {
        return { rect.left - margin, rect.top - margin, rect.right + margin,
                 rect.bottom + margin };
    }

    bool IsNumericCharacterAllowed(const DialogField& field, wchar_t ch)
    {
        return (ch >= L'0' && ch <= L'9') || (field.allowSign && ch == L'-');
    }

    std::wstring FilterNumericText(const DialogField& field, std::wstring_view text)
    {
        std::wstring filtered;
        filtered.reserve(text.size());
        for (const wchar_t ch : text)
        {
            if (IsNumericCharacterAllowed(field, ch))
            {
                filtered.push_back(ch);
            }
        }
        return filtered;
    }
}

void Dialog::Open(std::wstring title, std::vector<std::wstring> lines,
                  std::vector<DialogButton> buttons, float scale, const Theme& theme,
                  gfx::ITextRenderer& text, const gfx::Rect& windowBounds,
                  std::vector<DialogField> fields)
{
    std::vector<DialogPage> pages;
    pages.push_back({ L"", std::move(fields) });
    Open(std::move(title), std::move(lines), std::move(buttons), scale, theme, text,
         windowBounds, std::move(pages));
}

void Dialog::Open(std::wstring title, std::vector<std::wstring> lines,
                  std::vector<DialogButton> buttons, float scale, const Theme& theme,
                  gfx::ITextRenderer& text, const gfx::Rect& windowBounds,
                  std::vector<DialogPage> pages, int activePage)
{
    const bool releaseCapture = m_pointerCaptured;
    ResetInteraction();
    if (releaseCapture && m_callbacks.captureChanged)
    {
        m_callbacks.captureChanged(false);
    }
    m_title = std::move(title);
    m_lines = std::move(lines);
    m_buttons = std::move(buttons);
    m_pages = std::move(pages);
    m_activePage = m_pages.empty()
                       ? 0
                       : std::clamp(activePage, 0, static_cast<int>(m_pages.size()) - 1);
    m_fields.clear();
    if (!m_pages.empty())
    {
        m_fields = m_pages[static_cast<size_t>(m_activePage)].fields;
    }
    m_theme = &theme;
    m_text = &text;
    ComputeGeometry(scale, theme, text, windowBounds);
}

void Dialog::Relayout(float scale, const Theme& theme, gfx::ITextRenderer& text,
                      const gfx::Rect& windowBounds)
{
    if (!IsOpen())
    {
        return;
    }
    m_theme = &theme;
    m_text = &text;
    ComputeGeometry(scale, theme, text, windowBounds);
    if (IsChoiceOpen())
    {
        LayoutChoicePopup(theme, text, windowBounds);
    }
}

void Dialog::ComputeGeometry(float scale, const Theme& theme, gfx::ITextRenderer& text,
                             const gfx::Rect& windowBounds)
{
    m_scale = scale > 0.0f ? scale : 1.0f;
    m_windowBounds = windowBounds;
    m_lineBounds.assign(m_lines.size(), {});
    m_buttonBounds.assign(m_buttons.size(), {});
    m_fieldLabelBounds.assign(m_fields.size(), {});
    m_fieldBounds.assign(m_fields.size(), {});
    m_fieldSliderBounds.assign(m_fields.size(), {});
    m_fieldTrailingBounds.assign(m_fields.size(), {});
    m_pageBounds.assign(m_pages.size(), {});

    const bool hasPages = m_pages.size() > 1;
    const float tabStripHeight = hasPages ? kPageTabHeight * m_scale : 0.0f;
    const float tabGap = hasPages ? kPageTabGap * m_scale : 0.0f;

    const float lineHeight = text.LineHeight(theme.bodyStyle);
    float textWidth = text.MeasureWidth(m_title, theme.titleStyle);
    for (const std::wstring& line : m_lines)
    {
        textWidth = std::max(textWidth, text.MeasureWidth(line, theme.bodyStyle));
    }
    if (hasPages)
    {
        // 页签排在同一行，整体宽度也是对话框最小宽度的一部分。
        float pagesWidth = 0.0f;
        for (const DialogPage& page : m_pages)
        {
            pagesWidth += text.MeasureWidth(page.label, theme.bodyStyle) +
                          (kPageTabPadding * 2.0f + kPageTabItemGap) * m_scale;
        }
        textWidth = std::max(textWidth, pagesWidth);
    }

    float labelWidth = 0.0f;
    float trailingWidth = 0.0f;
    // 分页时按所有页里最宽/行数最多的一页定型，切页时对话框尺寸不变。
    const auto visitFields = [this, hasPages](auto&& visit)
    {
        if (hasPages)
        {
            for (const DialogPage& page : m_pages)
            {
                for (const DialogField& field : page.fields)
                {
                    visit(field);
                }
            }
        }
        else
        {
            for (const DialogField& field : m_fields)
            {
                visit(field);
            }
        }
    };
    visitFields(
        [&](const DialogField& field)
        {
            labelWidth = std::max(labelWidth,
                                  text.MeasureWidth(field.label, theme.bodyStyle) +
                                      kLabelGap * m_scale);
            if (!field.HasTrailing())
            {
                return;
            }
            const float reserve = field.trailingReserve > 0.0f
                                      ? field.trailingReserve
                                      : (field.trailingWidth > 0.0f ? field.trailingWidth
                                                                    : kTrailingWidth);
            trailingWidth = std::max(trailingWidth, (reserve + kTrailingGap) * m_scale);
        });
    if (!m_fields.empty() || hasPages)
    {
        textWidth = std::max(textWidth, labelWidth + kFieldMinWidth * m_scale + trailingWidth);
    }

    float buttonsWidth = 0.0f;
    for (size_t i = 0; i < m_buttons.size(); ++i)
    {
        const float width =
            std::max(kButtonMinWidth * m_scale,
                     text.MeasureWidth(m_buttons[i].label, theme.bodyStyle) +
                         kButtonPadding * 2.0f * m_scale);
        buttonsWidth += width;
        if (i + 1 < m_buttons.size())
        {
            buttonsWidth += kButtonGap * m_scale;
        }
    }

    const float maxWidth =
        std::max(windowBounds.Width() - kWindowMargin * 2.0f * m_scale, 240.0f * m_scale);
    const float width = std::min(
        std::max(kMinWidth * m_scale, std::max(textWidth, buttonsWidth) + kPadding * 2.0f * m_scale),
        maxWidth);

    float linesHeight = 0.0f;
    if (!m_lines.empty())
    {
        linesHeight = static_cast<float>(m_lines.size()) * lineHeight +
                      static_cast<float>(m_lines.size() - 1) * kLineGap * m_scale;
    }
    float fieldsHeight = 0.0f;
    size_t rowCount = m_fields.size();
    if (hasPages)
    {
        rowCount = 0;
        for (const DialogPage& page : m_pages)
        {
            rowCount = std::max(rowCount, page.fields.size());
        }
    }
    if (rowCount > 0)
    {
        fieldsHeight = static_cast<float>(rowCount) * kFieldHeight * m_scale +
                       static_cast<float>(rowCount - 1) * kFieldGap * m_scale;
    }
    const float formGap =
        ((!m_fields.empty() || hasPages) && !m_lines.empty()) ? kFormGap * m_scale : 0.0f;
    const float height = (kHeaderHeight + kContentTopGap + kContentBottomGap + kButtonHeight +
                          kBottomPadding) * m_scale + linesHeight + formGap + tabStripHeight +
                         tabGap + fieldsHeight;

    const float left = windowBounds.left + (windowBounds.Width() - width) * 0.5f;
    const float top = windowBounds.top + (windowBounds.Height() - height) * 0.5f;
    m_bounds = { left, top, left + width, top + height };
    m_titleRow = { left, top, left + width, top + kHeaderHeight * m_scale };

    float lineTop = m_titleRow.bottom + kContentTopGap * m_scale;
    for (size_t i = 0; i < m_lines.size(); ++i)
    {
        m_lineBounds[i] = { left + kPadding * m_scale, lineTop, left + width - kPadding * m_scale,
                            lineTop + lineHeight };
        lineTop += lineHeight + kLineGap * m_scale;
    }

    const float fieldLeft = left + kPadding * m_scale;
    const float fieldRight = left + width - kPadding * m_scale;
    const float tabsTop = lineTop + formGap;
    if (hasPages)
    {
        float tabLeft = fieldLeft;
        for (size_t i = 0; i < m_pages.size(); ++i)
        {
            const float tabWidth = text.MeasureWidth(m_pages[i].label, theme.bodyStyle) +
                                   kPageTabPadding * 2.0f * m_scale;
            m_pageBounds[i] = { tabLeft, tabsTop, tabLeft + tabWidth,
                                tabsTop + kPageTabHeight * m_scale };
            tabLeft += tabWidth + kPageTabItemGap * m_scale;
        }
    }

    if (!m_fields.empty())
    {
        float fieldTop = tabsTop + tabStripHeight + tabGap;
        for (size_t i = 0; i < m_fields.size(); ++i)
        {
            const DialogField& field = m_fields[i];
            const float rowTop = fieldTop;
            const float rowBottom = fieldTop + kFieldHeight * m_scale;
            m_fieldLabelBounds[i] = { fieldLeft, rowTop, fieldLeft + labelWidth, rowBottom };

            float controlRight = fieldRight;
            if (field.HasTrailing())
            {
                const float reserve = field.trailingReserve > 0.0f
                                          ? field.trailingReserve
                                          : (field.trailingWidth > 0.0f ? field.trailingWidth
                                                                        : kTrailingWidth);
                const float reservePx = reserve * m_scale;
                controlRight = fieldRight - reservePx - kTrailingGap * m_scale;
                m_fieldTrailingBounds[i] = { controlRight + kTrailingGap * m_scale, rowTop,
                                             fieldRight, rowBottom };
            }
            m_fieldBounds[i] = { fieldLeft + labelWidth, rowTop, controlRight, rowBottom };
            if (field.IsSlider())
            {
                // 滑块占左侧，输入框固定在右侧；两者共用同一行的纵向中心。
                const float editLeft =
                    std::max(fieldLeft + labelWidth,
                             controlRight - kSliderEditWidth * m_scale - kTrailingGap * m_scale);
                m_fieldSliderBounds[i] = { fieldLeft + labelWidth, rowTop, editLeft, rowBottom };
                m_fieldBounds[i] = { editLeft + kTrailingGap * m_scale, rowTop, controlRight,
                                     rowBottom };
            }
            fieldTop += (kFieldHeight + kFieldGap) * m_scale;
        }
    }

    const float buttonBottom = m_bounds.bottom - kBottomPadding * m_scale;
    const float buttonTop = buttonBottom - kButtonHeight * m_scale;
    float right = m_bounds.right - kPadding * m_scale;
    for (size_t i = m_buttons.size(); i-- > 0;)
    {
        const float buttonWidth =
            std::max(kButtonMinWidth * m_scale,
                     text.MeasureWidth(m_buttons[i].label, theme.bodyStyle) +
                         kButtonPadding * 2.0f * m_scale);
        m_buttonBounds[i] = { right - buttonWidth, buttonTop, right, buttonBottom };
        right -= buttonWidth + kButtonGap * m_scale;
    }
}

void Dialog::DrawChoiceField(gfx::IRenderer& renderer, gfx::ITextRenderer& text, size_t row,
                             bool trailing, const Theme& theme) const
{
    const DialogField& field = m_fields[row];
    const std::vector<std::wstring>& items = trailing ? field.trailingChoices : field.choices;
    const int selected = trailing
                             ? (field.trailingChoiceIndex != nullptr ? *field.trailingChoiceIndex
                                                                     : 0)
                             : (field.choiceIndex != nullptr ? *field.choiceIndex : 0);
    const gfx::Rect& box = trailing ? m_fieldTrailingBounds[row] : m_fieldBounds[row];
    if (items.empty() || box.IsEmpty())
    {
        return;
    }

    const bool open =
        static_cast<int>(row) == m_openChoiceRow && trailing == m_openChoiceTrailing;
    const bool focused = !open && !trailing && static_cast<int>(row) == m_focusedField;

    const float radius = 4.0f * m_scale;
    const gfx::Color fill = open ? theme.controlPressed : theme.panelRaised;
    renderer.FillRoundedRect(box, radius, fill);
    gfx::Color border = theme.border;
    if (open)
    {
        border = theme.accent;
    }
    else if (focused && theme.showFocusRing)
    {
        border = theme.focusRing;
    }
    renderer.StrokeRoundedRect(box, radius, std::max(1.0f, m_scale), border);

    const float inset = 10.0f * m_scale;
    const float arrowSlot = 18.0f * m_scale;
    gfx::TextStyle style = theme.bodyStyle;
    style.color = theme.textPrimary;
    const int index = std::clamp(selected, 0, static_cast<int>(items.size()) - 1);
    text.DrawTextLeft(
        renderer, { box.left + inset, box.top, box.right - inset - arrowSlot, box.bottom }, 0.0f,
        items[static_cast<size_t>(index)], style);

    gfx::TextStyle arrowStyle = theme.captionStyle;
    arrowStyle.color = theme.textSecondary;
    text.DrawTextRight(
        renderer, { box.right - inset - arrowSlot, box.top, box.right - inset, box.bottom }, 0.0f,
        L"▼", arrowStyle);
}

void Dialog::Draw(const WidgetDrawContext& context) const
{
    if (!IsOpen())
    {
        return;
    }

    gfx::IRenderer& renderer = context.renderer;
    gfx::ITextRenderer& text = context.text;
    const Theme& theme = context.theme;
    const float scale = m_scale;
    const float radius = kRadius * scale;
    renderer.FillRect(m_windowBounds, { 0.0f, 0.0f, 0.0f, 0.45f });
    renderer.FillRoundedRect(Expand(m_bounds, 12.0f * scale), radius + 12.0f * scale,
                             { 0.0f, 0.0f, 0.0f, 0.4f });
    renderer.FillRoundedRect(m_bounds, radius, theme.menuBackground);
    renderer.StrokeRoundedRect(m_bounds, radius, std::max(1.0f, scale), theme.border);

    text.DrawTextLeft(renderer, m_titleRow, kPadding * scale, m_title, theme.titleStyle);
    const float hairline = std::max(1.0f, scale);
    renderer.FillRect({ m_bounds.left + kPadding * scale, m_titleRow.bottom,
                        m_bounds.right - kPadding * scale, m_titleRow.bottom + hairline },
                      theme.border);

    gfx::TextStyle lineStyle = theme.bodyStyle;
    lineStyle.color = theme.textSecondary;
    for (size_t i = 0; i < m_lines.size(); ++i)
    {
        text.DrawTextLeft(renderer, m_lineBounds[i], 0.0f, m_lines[i], lineStyle);
    }

    for (size_t i = 0; i < m_pageBounds.size(); ++i)
    {
        if (m_pageBounds[i].IsEmpty())
        {
            continue;
        }
        const bool active = static_cast<int>(i) == m_activePage;
        gfx::TextStyle pageStyle = theme.bodyStyle;
        pageStyle.color = active ? theme.textPrimary : theme.textSecondary;
        text.DrawTextCentered(renderer, m_pageBounds[i], m_pages[i].label, pageStyle);
        if (active)
        {
            const float underline = std::max(2.0f * scale, 1.5f);
            renderer.FillRect({ m_pageBounds[i].left + 6.0f * scale,
                                m_pageBounds[i].bottom - underline,
                                m_pageBounds[i].right - 6.0f * scale,
                                m_pageBounds[i].bottom },
                              theme.accent);
        }
    }

    for (size_t i = 0; i < m_fields.size(); ++i)
    {
        const DialogField& field = m_fields[i];
        text.DrawTextLeft(renderer, m_fieldLabelBounds[i], 0.0f, field.label, lineStyle);
        if (field.IsAction())
        {
            DrawActionField(renderer, text, i, theme);
        }
        else if (field.IsCheckbox())
        {
            DrawCheckbox(renderer, text, m_fieldBounds[i], L"", *field.checked, false,
                         static_cast<int>(i) == m_focusedField, scale, theme);
        }
        else if (field.edit != nullptr)
        {
            if (field.IsSlider())
            {
                DrawSliderField(renderer, i, theme);
            }
            DrawTextField(renderer, text, *field.edit, m_fieldBounds[i], scale,
                          static_cast<int>(i) == m_focusedField, m_caretVisible, theme);
            if (!field.trailingChoices.empty())
            {
                DrawChoiceField(renderer, text, i, true, theme);
            }
        }
        else if (field.IsChoice())
        {
            DrawChoiceField(renderer, text, i, false, theme);
            if (field.trailingChoices.empty() && field.trailingSwatch)
            {
                DrawSwatch(renderer, i, theme);
            }
            if (!field.trailingChoices.empty())
            {
                DrawChoiceField(renderer, text, i, true, theme);
            }
        }
        else
        {
            gfx::TextStyle valueStyle = theme.bodyStyle;
            valueStyle.color = theme.textPrimary;
            text.DrawTextLeft(renderer, m_fieldBounds[i], 0.0f, field.value, valueStyle);
            // 信息行也可以只挂一个颜色块，例如描边颜色。
            if (field.trailingSwatch && field.trailingChoices.empty())
            {
                DrawSwatch(renderer, i, theme);
            }
        }
    }

    for (size_t i = 0; i < m_buttons.size(); ++i)
    {
        const DialogButton& button = m_buttons[i];
        const gfx::Rect& box = m_buttonBounds[i];
        const bool hot = static_cast<int>(i) == m_hoveredButton;
        const bool down = static_cast<int>(i) == m_pressedButton;

        gfx::Color fill = theme.panelRaised;
        if (button.primary)
        {
            fill = down ? theme.accentPressed : (hot ? theme.accentHover : theme.accent);
        }
        else if (down)
        {
            fill = theme.controlPressed;
        }
        else if (hot)
        {
            fill = theme.controlHover;
        }

        const float buttonRadius = 4.0f * scale;
        renderer.FillRoundedRect(box, buttonRadius, fill);
        if (!button.primary)
        {
            renderer.StrokeRoundedRect(box, buttonRadius, std::max(1.0f, scale), theme.border);
        }
        if (static_cast<int>(i) == m_focusedButton && theme.showFocusRing)
        {
            const float inset = 2.0f * scale;
            renderer.StrokeRoundedRect(
                { box.left - inset, box.top - inset, box.right + inset, box.bottom + inset },
                buttonRadius + inset, std::max(1.0f, 1.2f * scale), theme.focusRing);
        }

        gfx::TextStyle buttonStyle = theme.bodyStyle;
        if (button.primary)
        {
            buttonStyle.color = theme.onAccent;
        }
        else
        {
            buttonStyle.color = hot || down ? theme.textPrimary : theme.textSecondary;
        }
        text.DrawTextCentered(renderer, box, button.label, buttonStyle);
    }

    if (IsChoiceOpen())
    {
        m_choicePopup.Draw(renderer, text, theme, m_choiceHover, m_choicePressed);
    }
}

void Dialog::DrawSwatch(gfx::IRenderer& renderer, size_t row, const Theme& theme) const
{
    const DialogField& field = m_fields[row];
    const gfx::Rect& box = m_fieldTrailingBounds[row];
    if (box.IsEmpty())
    {
        return;
    }
    const float radius = 4.0f * m_scale;
    if (field.swatchColor.a < 1.0f)
    {
        DrawCheckerboard(renderer, box, 6.0f * m_scale);
    }
    renderer.FillRoundedRect(box, radius, field.swatchColor);
    renderer.StrokeRoundedRect(box, radius, std::max(1.0f, m_scale),
                               field.swatchActive ? theme.accent : theme.border);
}

void Dialog::SetFieldSwatch(size_t index, gfx::Color color, bool active)
{
    if (index >= m_fields.size())
    {
        return;
    }
    DialogField& field = m_fields[index];
    field.trailingSwatch = true;
    field.swatchColor = color;
    field.swatchActive = active;
}

void Dialog::DrawSliderField(gfx::IRenderer& renderer, size_t row, const Theme& theme) const
{
    const DialogField& field = m_fields[row];
    const gfx::Rect& box = m_fieldSliderBounds[row];
    if (box.IsEmpty())
    {
        return;
    }
    const float trackHeight = 4.0f * m_scale;
    const float inset = 8.0f * m_scale;
    const float centerY = (box.top + box.bottom) * 0.5f;
    const gfx::Rect track{ box.left + inset, centerY - trackHeight * 0.5f,
                           box.right - inset, centerY + trackHeight * 0.5f };
    const int value = SliderValue(field);
    const int span = std::max(1, field.sliderMax - field.sliderMin);
    const float position = std::clamp(
        static_cast<float>(value - field.sliderMin) / static_cast<float>(span), 0.0f, 1.0f);

    renderer.FillRoundedRect(track, trackHeight * 0.5f, theme.track);
    const float fillRight = track.left + track.Width() * position;
    if (fillRight > track.left)
    {
        renderer.FillRoundedRect({ track.left, track.top, fillRight, track.bottom },
                                 trackHeight * 0.5f, theme.accent);
    }

    const float thumbRadius = 6.0f * m_scale;
    const float thumbX = std::clamp(
        fillRight, track.left + thumbRadius,
        std::max(track.right - thumbRadius, track.left + thumbRadius));
    const bool active = static_cast<int>(row) == m_draggingSliderRow;
    if (active)
    {
        const float halo = thumbRadius + 4.0f * m_scale;
        renderer.FillRoundedRect({ thumbX - halo, centerY - halo, thumbX + halo, centerY + halo },
                                 halo, { theme.accent.r, theme.accent.g, theme.accent.b, 0.25f });
    }
    renderer.FillRoundedRect({ thumbX - thumbRadius, centerY - thumbRadius,
                               thumbX + thumbRadius, centerY + thumbRadius },
                             thumbRadius, theme.thumb);
}

void Dialog::DrawActionField(gfx::IRenderer& renderer, gfx::ITextRenderer& text, size_t row,
                             const Theme& theme) const
{
    const DialogField& field = m_fields[row];
    const gfx::Rect& box = m_fieldBounds[row];
    if (box.IsEmpty())
    {
        return;
    }
    const bool down = static_cast<int>(row) == m_pressedActionRow;
    const bool hot = static_cast<int>(row) == m_hoveredActionRow;
    const float radius = 4.0f * m_scale;
    const gfx::Color fill = down ? theme.controlPressed
                                 : (hot ? theme.controlHover : theme.panelRaised);
    renderer.FillRoundedRect(box, radius, fill);
    renderer.StrokeRoundedRect(box, radius, std::max(1.0f, m_scale), theme.border);
    gfx::TextStyle style = theme.bodyStyle;
    style.color = hot || down ? theme.textPrimary : theme.textSecondary;
    text.DrawTextCentered(renderer, box, field.value, style);
}

int Dialog::SliderValue(const DialogField& field) const
{
    if (field.edit == nullptr)
    {
        return field.sliderMin;
    }
    // 输入框只收数字，直接按文本解析；空串取下界。
    int value = 0;
    bool hasDigit = false;
    for (const wchar_t ch : field.edit->Text())
    {
        if (ch < L'0' || ch > L'9')
        {
            continue;
        }
        hasDigit = true;
        value = value * 10 + (ch - L'0');
        if (value > 1000000)
        {
            value = 1000000;
            break;
        }
    }
    if (!hasDigit)
    {
        return field.sliderMin;
    }
    return std::clamp(value, field.sliderMin, field.sliderMax);
}

void Dialog::UpdateSliderFromX(size_t row, float x)
{
    if (row >= m_fields.size())
    {
        return;
    }
    DialogField& field = m_fields[row];
    const gfx::Rect& box = m_fieldSliderBounds[row];
    if (!field.IsSlider() || box.IsEmpty())
    {
        return;
    }
    const float inset = 8.0f * m_scale;
    const float left = box.left + inset;
    const float right = std::max(box.right - inset, left + 1.0f);
    const float position = std::clamp((x - left) / (right - left), 0.0f, 1.0f);
    const int span = std::max(1, field.sliderMax - field.sliderMin);
    const int value = std::clamp(
        field.sliderMin + static_cast<int>(std::lround(position * static_cast<float>(span))),
        field.sliderMin, field.sliderMax);
    if (SliderValue(field) == value && field.edit->Text() == std::to_wstring(value))
    {
        return;
    }
    field.edit->SetText(std::to_wstring(value));
    if (m_callbacks.fieldEdited)
    {
        m_callbacks.fieldEdited();
    }
    RequestInvalidate();
}

void Dialog::Close()
{
    const bool releaseCapture = m_pointerCaptured;
    ResetInteraction();
    if (releaseCapture && m_callbacks.captureChanged)
    {
        m_callbacks.captureChanged(false);
    }
    m_bounds = {};
    m_titleRow = {};
    m_title.clear();
    m_lines.clear();
    m_lineBounds.clear();
    m_pages.clear();
    m_pageBounds.clear();
    m_activePage = 0;
    m_buttons.clear();
    m_buttonBounds.clear();
    m_fields.clear();
    m_fieldLabelBounds.clear();
    m_fieldBounds.clear();
    m_fieldTrailingBounds.clear();
    m_theme = nullptr;
    m_text = nullptr;
    m_caretVisible = false;
}

void Dialog::SetPage(int index)
{
    if (index < 0 || index >= static_cast<int>(m_pages.size()) || index == m_activePage)
    {
        return;
    }
    const int previous = m_focusedField;
    m_activePage = index;
    m_fields = m_pages[static_cast<size_t>(index)].fields;
    m_draggingSliderRow = -1;
    m_hoveredActionRow = -1;
    m_pressedActionRow = -1;
    ResetChoice();
    m_focusedField = -1;
    m_focusedButton = -1;
    if (previous >= 0 && m_callbacks.fieldFocused)
    {
        m_callbacks.fieldFocused(previous, -1);
    }
    if (m_theme != nullptr && m_text != nullptr)
    {
        ComputeGeometry(m_scale, *m_theme, *m_text, m_windowBounds);
    }
    RequestInvalidate();
}

bool Dialog::OpenChoice(size_t row, bool trailing)
{
    if (m_theme == nullptr || m_text == nullptr || row >= m_fields.size())
    {
        return false;
    }
    const DialogField& field = m_fields[row];
    const std::vector<std::wstring>& items = trailing ? field.trailingChoices : field.choices;
    const gfx::Rect& anchor = trailing ? m_fieldTrailingBounds[row] : m_fieldBounds[row];
    if (items.empty() || anchor.IsEmpty())
    {
        return false;
    }

    m_openChoiceRow = static_cast<int>(row);
    m_openChoiceTrailing = trailing;
    m_choicePressed = -1;
    const int* selection = trailing ? field.trailingChoiceIndex : field.choiceIndex;
    m_choiceHover = selection != nullptr ? *selection : -1;
    LayoutChoicePopup(*m_theme, *m_text, m_windowBounds);
    RequestInvalidate();
    return true;
}

void Dialog::LayoutChoicePopup(const Theme& theme, gfx::ITextRenderer& text,
                               const gfx::Rect& windowBounds)
{
    const int row = m_openChoiceRow;
    if (row < 0 || row >= static_cast<int>(m_fields.size()))
    {
        return;
    }
    const DialogField& field = m_fields[static_cast<size_t>(row)];
    const std::vector<std::wstring>& items =
        m_openChoiceTrailing ? field.trailingChoices : field.choices;
    const int* selection = m_openChoiceTrailing ? field.trailingChoiceIndex : field.choiceIndex;
    const gfx::Rect& anchor = m_openChoiceTrailing
                                  ? m_fieldTrailingBounds[static_cast<size_t>(row)]
                                  : m_fieldBounds[static_cast<size_t>(row)];

    std::vector<MenuEntry> entries;
    entries.reserve(items.size());
    for (size_t i = 0; i < items.size(); ++i)
    {
        MenuEntry entry;
        entry.label = items[i];
        entry.checked = selection != nullptr && *selection == static_cast<int>(i);
        entries.push_back(std::move(entry));
    }
    m_choicePopup.Layout(anchor, std::move(entries), m_scale, theme, text, windowBounds,
                         MenuAnchor::Below, anchor.Width() / m_scale);
}

void Dialog::CloseChoice()
{
    if (!IsChoiceOpen() && m_choiceHover < 0 && m_choicePressed < 0)
    {
        return;
    }
    const bool releaseCapture = m_pointerCaptured;
    ResetChoice();
    if (releaseCapture)
    {
        SetPointerCapture(false);
    }
    RequestInvalidate();
}

void Dialog::ResetChoice() noexcept
{
    m_openChoiceRow = -1;
    m_openChoiceTrailing = false;
    m_choiceHover = -1;
    m_choicePressed = -1;
    m_choicePopup.Clear();
}

void Dialog::ResetInteraction() noexcept
{
    ResetChoice();
    m_hoveredButton = -1;
    m_pressedButton = -1;
    m_focusedField = -1;
    m_focusedButton = -1;
    m_draggingSliderRow = -1;
    m_hoveredActionRow = -1;
    m_pressedActionRow = -1;
    m_pointerCaptured = false;
}

ui::TextField* Dialog::FocusedEdit()
{
    if (m_focusedField < 0 || m_focusedField >= static_cast<int>(m_fields.size()))
    {
        return nullptr;
    }
    return m_fields[static_cast<size_t>(m_focusedField)].edit;
}

const ui::TextField* Dialog::FocusedEdit() const
{
    if (m_focusedField < 0 || m_focusedField >= static_cast<int>(m_fields.size()))
    {
        return nullptr;
    }
    return m_fields[static_cast<size_t>(m_focusedField)].edit;
}

void Dialog::FocusField(int index)
{
    if (index < 0 || index >= static_cast<int>(m_fields.size()))
    {
        index = -1;
    }
    else
    {
        const DialogField& field = m_fields[static_cast<size_t>(index)];
        if (field.IsAction() ||
            (field.IsInfo() && !field.trailingSwatch && !field.IsCheckbox()))
        {
            index = -1;
        }
    }
    const int previous = m_focusedField;
    m_focusedField = index;
    m_focusedButton = -1;
    if (m_callbacks.fieldFocused)
    {
        m_callbacks.fieldFocused(previous, index);
    }
    RequestInvalidate();
}

void Dialog::FocusButton(int index)
{
    if (index < 0 || index >= static_cast<int>(m_buttons.size()))
    {
        index = -1;
    }
    const int previous = m_focusedField;
    m_focusedField = -1;
    m_focusedButton = index;
    if (previous >= 0 && m_callbacks.fieldFocused)
    {
        m_callbacks.fieldFocused(previous, -1);
    }
    RequestInvalidate();
}

void Dialog::CycleFocus(int direction)
{
    const int fields = static_cast<int>(m_fields.size());
    const int buttons = static_cast<int>(m_buttons.size());
    const int total = fields + buttons;
    if (total <= 0)
    {
        return;
    }
    const auto focusable = [this, fields](int index)
    {
        if (index >= fields)
        {
            return true;
        }
        const DialogField& field = m_fields[static_cast<size_t>(index)];
        return !field.IsAction() &&
               (!field.IsInfo() || field.trailingSwatch || field.IsCheckbox());
    };
    int index = m_focusedField >= 0
                    ? m_focusedField
                    : (m_focusedButton >= 0 ? fields + m_focusedButton
                                            : (direction > 0 ? -1 : 0));
    for (int step = 0; step < total; ++step)
    {
        index = (index + direction + total) % total;
        if (focusable(index))
        {
            if (index < fields)
            {
                FocusField(index);
                if (ui::TextField* edit = FocusedEdit())
                {
                    edit->SelectAll();
                }
            }
            else
            {
                FocusButton(index - fields);
            }
            return;
        }
    }
}

void Dialog::MoveChoiceHover(int direction)
{
    const int count = ChoiceCount();
    if (count <= 0)
    {
        return;
    }
    const int next = direction > 0 ? (m_choiceHover + 1) % count
                                   : (m_choiceHover <= 0 ? count - 1 : m_choiceHover - 1);
    if (next != m_choiceHover)
    {
        m_choiceHover = next;
        RequestInvalidate();
    }
}

bool Dialog::OnPointerDown(const PointerInput& in)
{
    if (!IsOpen() || in.button != PointerButton::Left)
    {
        return false;
    }
    if (IsChoiceOpen())
    {
        const int item = HitTestChoiceItem(in.x, in.y);
        if (item >= 0)
        {
            m_choiceHover = item;
            m_choicePressed = item;
            SetPointerCapture(true);
            RequestInvalidate();
        }
        else if (!ChoicePopupContains(in.x, in.y))
        {
            CloseChoice();
        }
        return true;
    }

    const int field = HitTestField(in.x, in.y);
    if (field < 0 && m_pages.size() > 1)
    {
        // 页签不与表单行重叠；没有命中字段时再检查分页。
        for (size_t i = 0; i < m_pageBounds.size(); ++i)
        {
            if (!m_pageBounds[i].IsEmpty() && m_pageBounds[i].Contains(in.x, in.y))
            {
                SetPage(static_cast<int>(i));
                return true;
            }
        }
    }
    const int actionRow = HitTestActionRow(in.x, in.y);
    if (actionRow >= 0)
    {
        m_pressedActionRow = actionRow;
        m_hoveredActionRow = actionRow;
        SetPointerCapture(true);
        RequestInvalidate();
        return true;
    }
    if (field >= 0)
    {
        FocusField(field);
        DialogField& formField = m_fields[static_cast<size_t>(field)];
        if (formField.IsCheckbox())
        {
            *formField.checked = !*formField.checked;
            if (m_callbacks.fieldEdited)
            {
                m_callbacks.fieldEdited();
            }
            RequestInvalidate();
            return true;
        }
        if (formField.IsSlider() &&
            m_fieldSliderBounds[static_cast<size_t>(field)].Contains(in.x, in.y))
        {
            m_draggingSliderRow = field;
            SetPointerCapture(true);
            UpdateSliderFromX(static_cast<size_t>(field), in.x);
            return true;
        }
        gfx::Rect trailing{};
        const bool onTrailing = FieldTrailingBounds(static_cast<size_t>(field), &trailing) &&
                                trailing.Contains(in.x, in.y);
        if (onTrailing)
        {
            if (!formField.trailingChoices.empty())
            {
                OpenChoice(static_cast<size_t>(field), true);
            }
            else if (formField.trailingSwatch && m_callbacks.swatchRequested)
            {
                m_callbacks.swatchRequested(field);
            }
        }
        else if (formField.IsChoice())
        {
            OpenChoice(static_cast<size_t>(field), false);
        }
        else if (formField.edit != nullptr && m_callbacks.textSelectionRequested)
        {
            m_callbacks.textSelectionRequested(field, in.x, in.y, in.shift);
        }
        return true;
    }

    m_hoveredButton = HitTestButton(in.x, in.y);
    m_pressedButton = m_hoveredButton;
    FocusButton(m_pressedButton);
    if (m_pressedButton >= 0)
    {
        SetPointerCapture(true);
    }
    RequestInvalidate();
    return true;
}

bool Dialog::OnPointerMove(const PointerInput& in)
{
    if (!IsOpen())
    {
        return false;
    }
    if (m_draggingSliderRow >= 0)
    {
        UpdateSliderFromX(static_cast<size_t>(m_draggingSliderRow), in.x);
        return true;
    }
    if (!IsChoiceOpen())
    {
        const int action = HitTestActionRow(in.x, in.y);
        if (action != m_hoveredActionRow)
        {
            m_hoveredActionRow = action;
            RequestInvalidate();
        }
    }
    if (IsChoiceOpen())
    {
        const int item = HitTestChoiceItem(in.x, in.y);
        if (item != m_choiceHover)
        {
            m_choiceHover = item;
            RequestInvalidate();
        }
    }
    else
    {
        const int hovered = HitTestButton(in.x, in.y);
        if (hovered != m_hoveredButton)
        {
            m_hoveredButton = hovered;
            RequestInvalidate();
        }
    }
    return true;
}

void Dialog::OnPointerUp(const PointerInput& in)
{
    if (m_pressedActionRow >= 0)
    {
        const int pressed = m_pressedActionRow;
        m_pressedActionRow = -1;
        SetPointerCapture(false);
        RequestInvalidate();
        if (HitTestActionRow(in.x, in.y) == pressed && m_callbacks.command)
        {
            m_callbacks.command(m_fields[static_cast<size_t>(pressed)].actionCommand);
        }
        return;
    }
    if (m_draggingSliderRow >= 0)
    {
        UpdateSliderFromX(static_cast<size_t>(m_draggingSliderRow), in.x);
        m_draggingSliderRow = -1;
        SetPointerCapture(false);
        RequestInvalidate();
        return;
    }
    if (m_choicePressed >= 0)
    {
        m_choicePressed = -1;
        SetPointerCapture(false);
        RequestInvalidate();
        const int item = HitTestChoiceItem(in.x, in.y);
        if (item >= 0 && m_callbacks.choiceSelected)
        {
            m_callbacks.choiceSelected(m_openChoiceRow, m_openChoiceTrailing, item);
        }
        else
        {
            CloseChoice();
        }
        return;
    }
    if (m_pressedButton >= 0)
    {
        const int pressed = m_pressedButton;
        m_pressedButton = -1;
        SetPointerCapture(false);
        RequestInvalidate();
        if (HitTestButton(in.x, in.y) == pressed && m_callbacks.command)
        {
            m_callbacks.command(m_buttons[static_cast<size_t>(pressed)].command);
        }
    }
}

void Dialog::PointerLeave()
{
    bool changed = false;
    if (m_hoveredButton >= 0)
    {
        m_hoveredButton = -1;
        changed = true;
    }
    if (m_hoveredActionRow >= 0)
    {
        m_hoveredActionRow = -1;
        changed = true;
    }
    if (changed)
    {
        RequestInvalidate();
    }
}

void Dialog::CancelPointer() noexcept
{
    m_pressedButton = -1;
    m_choicePressed = -1;
    m_draggingSliderRow = -1;
    m_pressedActionRow = -1;
    m_pointerCaptured = false;
}

void Dialog::SetPointerCapture(bool captured)
{
    if (m_pointerCaptured == captured)
    {
        return;
    }
    m_pointerCaptured = captured;
    if (m_callbacks.captureChanged)
    {
        m_callbacks.captureChanged(captured);
    }
}

void Dialog::RequestInvalidate() const
{
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

bool Dialog::OnKey(const KeyInput& in)
{
    if (!IsOpen())
    {
        return false;
    }
    if (IsChoiceOpen())
    {
        switch (in.key)
        {
        case key::Escape:
            CloseChoice();
            return true;
        case key::Up:
            MoveChoiceHover(-1);
            return true;
        case key::Down:
            MoveChoiceHover(1);
            return true;
        case key::Enter:
        case key::Space:
            if (m_choiceHover >= 0 && m_choiceHover < ChoiceCount() &&
                m_callbacks.choiceSelected)
            {
                m_callbacks.choiceSelected(m_openChoiceRow, m_openChoiceTrailing, m_choiceHover);
            }
            else
            {
                CloseChoice();
            }
            return true;
        case key::Tab:
            CloseChoice();
            return true;
        default:
            return true;
        }
    }

    if ((in.key == key::Enter || in.key == key::Space) && m_focusedField >= 0 &&
        m_focusedField < static_cast<int>(m_fields.size()))
    {
        DialogField& field = m_fields[static_cast<size_t>(m_focusedField)];
        if (field.IsCheckbox())
        {
            *field.checked = !*field.checked;
            if (m_callbacks.fieldEdited)
            {
                m_callbacks.fieldEdited();
            }
            RequestInvalidate();
            return true;
        }
        if (field.IsChoice())
        {
            OpenChoice(static_cast<size_t>(m_focusedField), false);
            return true;
        }
    }
    if (in.key == key::Escape)
    {
        if (m_callbacks.cancel)
        {
            m_callbacks.cancel();
        }
        return true;
    }
    if (in.key == key::Enter)
    {
        const int target = m_focusedButton >= 0 ? m_focusedButton : PrimaryIndex();
        if (target >= 0 && m_callbacks.command)
        {
            m_callbacks.command(m_buttons[static_cast<size_t>(target)].command);
        }
        return true;
    }
    if (in.key == key::Space && m_focusedButton >= 0 && m_callbacks.command)
    {
        m_callbacks.command(m_buttons[static_cast<size_t>(m_focusedButton)].command);
        return true;
    }
    if (in.key == key::Tab)
    {
        CycleFocus(in.shift ? -1 : 1);
        return true;
    }
    if (ui::TextField* edit = FocusedEdit())
    {
        const DialogField& field = m_fields[static_cast<size_t>(m_focusedField)];
        ui::TextEditOptions options;
        options.digitsOnly = field.numeric;
        options.allowSign = field.allowSign;
        const ui::TextEditResult result =
            ui::HandleTextFieldKey(*edit, in.key, in.shift, in.control, options);
        if (result.handled)
        {
            if (m_callbacks.fieldEdited)
            {
                m_callbacks.fieldEdited();
            }
            RequestInvalidate();
        }
    }
    return true;
}

bool Dialog::OnChar(wchar_t ch)
{
    if (!IsOpen() || IsChoiceOpen())
    {
        return IsOpen();
    }
    if (ui::TextField* edit = FocusedEdit())
    {
        const DialogField& field = m_fields[static_cast<size_t>(m_focusedField)];
        const bool allowed = !field.numeric || IsNumericCharacterAllowed(field, ch);
        if (allowed && edit->Insert(ch) && m_callbacks.fieldEdited)
        {
            m_callbacks.fieldEdited();
        }
    }
    return true;
}

bool Dialog::IsInputActive() const noexcept
{
    return IsOpen() && !IsChoiceOpen() && FocusedEdit() != nullptr;
}

ui::TextField* Dialog::InputField() noexcept
{
    return FocusedEdit();
}

const ui::TextField* Dialog::InputField() const noexcept
{
    return FocusedEdit();
}

gfx::Rect Dialog::InputBounds() const noexcept
{
    gfx::Rect bounds{};
    return m_focusedField >= 0 &&
                   FieldBounds(static_cast<size_t>(m_focusedField), &bounds)
               ? bounds
               : gfx::Rect{};
}

gfx::Rect Dialog::InputCaretBounds() const
{
    const ui::TextField* edit = FocusedEdit();
    if (edit == nullptr || m_theme == nullptr || m_text == nullptr)
    {
        return {};
    }
    return TextFieldCaretBounds(*m_text, *edit, InputBounds(), m_scale, *m_theme);
}

bool Dialog::BeginComposition()
{
    ui::TextField* edit = FocusedEdit();
    if (!IsInputActive() || edit == nullptr)
    {
        return false;
    }
    edit->BeginComposition();
    return true;
}

void Dialog::ClearComposition()
{
    if (ui::TextField* edit = FocusedEdit(); edit != nullptr)
    {
        edit->ClearComposition();
        RequestInvalidate();
    }
}

void Dialog::OnTextChanged()
{
    if (m_callbacks.fieldEdited)
    {
        m_callbacks.fieldEdited();
    }
    RequestInvalidate();
}

bool Dialog::UpdateComposition(std::wstring_view composition)
{
    if (!IsOpen() || IsChoiceOpen())
    {
        return false;
    }
    ui::TextField* edit = FocusedEdit();
    if (edit == nullptr)
    {
        return false;
    }
    const DialogField& field = m_fields[static_cast<size_t>(m_focusedField)];
    if (field.numeric)
    {
        edit->UpdateComposition(FilterNumericText(field, composition));
    }
    else
    {
        edit->UpdateComposition(composition);
    }
    return true;
}

bool Dialog::CommitComposition(std::wstring_view text)
{
    if (!IsOpen() || IsChoiceOpen())
    {
        return false;
    }
    ui::TextField* edit = FocusedEdit();
    if (edit == nullptr)
    {
        return false;
    }
    const DialogField& field = m_fields[static_cast<size_t>(m_focusedField)];
    bool changed = false;
    if (field.numeric)
    {
        const std::wstring filtered = FilterNumericText(field, text);
        edit->ClearComposition();
        if (!filtered.empty())
        {
            changed = edit->Insert(filtered);
        }
    }
    else
    {
        changed = edit->CommitComposition(text);
    }
    if (changed && m_callbacks.fieldEdited)
    {
        m_callbacks.fieldEdited();
    }
    if (changed)
    {
        RequestInvalidate();
    }
    return changed;
}

int Dialog::HitTestChoiceItem(float x, float y) const
{
    if (!IsChoiceOpen())
    {
        return -1;
    }
    return m_choicePopup.HitTestItem(x, y);
}

bool Dialog::ChoiceItemBounds(int index, gfx::Rect* outBounds) const
{
    return IsChoiceOpen() && m_choicePopup.ItemBounds(index, outBounds);
}

bool Dialog::ChoicePopupContains(float x, float y) const
{
    return IsChoiceOpen() && m_choicePopup.Bounds().Contains(x, y);
}

int Dialog::ChoiceCount() const noexcept
{
    const int row = m_openChoiceRow;
    if (row < 0 || row >= static_cast<int>(m_fields.size()))
    {
        return 0;
    }
    const DialogField& field = m_fields[static_cast<size_t>(row)];
    return static_cast<int>((m_openChoiceTrailing ? field.trailingChoices : field.choices).size());
}

void Dialog::SetFieldValue(size_t index, std::wstring value)
{
    if (index < m_fields.size())
    {
        m_fields[index].value = std::move(value);
    }
}

CursorKind Dialog::CursorAt(float x, float y) const
{
    if (!IsOpen())
    {
        return CursorKind::Arrow;
    }
    if (IsChoiceOpen())
    {
        return HitTestChoiceItem(x, y) >= 0 ? CursorKind::Hand : CursorKind::Arrow;
    }
    const int row = HitTestField(x, y);
    if (row >= 0)
    {
        const DialogField& field = m_fields[static_cast<size_t>(row)];
        gfx::Rect trailing{};
        const bool onTrailing = FieldTrailingBounds(static_cast<size_t>(row), &trailing) &&
                                trailing.Contains(x, y);
        if (!onTrailing && field.edit != nullptr)
        {
            return CursorKind::IBeam;
        }
        if (onTrailing || field.IsChoice())
        {
            return CursorKind::Hand;
        }
    }
    return HitTestButton(x, y) >= 0 ? CursorKind::Hand : CursorKind::Arrow;
}

int Dialog::HitTestButton(float x, float y) const
{
    if (!IsOpen() || !m_bounds.Contains(x, y))
    {
        return -1;
    }
    for (size_t i = 0; i < m_buttonBounds.size(); ++i)
    {
        if (m_buttonBounds[i].Contains(x, y))
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool Dialog::ButtonBounds(size_t index, gfx::Rect* outBounds) const
{
    if (index >= m_buttonBounds.size())
    {
        return false;
    }
    if (outBounds != nullptr)
    {
        *outBounds = m_buttonBounds[index];
    }
    return true;
}

int Dialog::HitTestField(float x, float y) const
{
    if (!IsOpen() || !m_bounds.Contains(x, y))
    {
        return -1;
    }
    for (size_t i = 0; i < m_fieldBounds.size(); ++i)
    {
        // 只读信息行不参与聚焦；但挂了颜色块或复选框的行仍可点。
        if (m_fields[i].IsInfo() && !m_fields[i].trailingSwatch && !m_fields[i].IsCheckbox())
        {
            continue;
        }
        if (m_fieldBounds[i].Contains(x, y) ||
            (i < m_fieldSliderBounds.size() && m_fieldSliderBounds[i].Contains(x, y)) ||
            (i < m_fieldTrailingBounds.size() && m_fieldTrailingBounds[i].Contains(x, y)) ||
            (m_fields[i].IsCheckbox() && m_fieldLabelBounds[i].Contains(x, y)))
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int Dialog::HitTestActionRow(float x, float y) const
{
    if (!IsOpen() || !m_bounds.Contains(x, y))
    {
        return -1;
    }
    for (size_t i = 0; i < m_fieldBounds.size(); ++i)
    {
        if (m_fields[i].IsAction() && m_fieldBounds[i].Contains(x, y))
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool Dialog::FieldBounds(size_t index, gfx::Rect* outBounds) const
{
    if (index >= m_fieldBounds.size())
    {
        return false;
    }
    if (outBounds != nullptr)
    {
        *outBounds = m_fieldBounds[index];
    }
    return true;
}

bool Dialog::FieldTrailingBounds(size_t index, gfx::Rect* outBounds) const
{
    if (index >= m_fieldTrailingBounds.size() || m_fieldTrailingBounds[index].IsEmpty())
    {
        return false;
    }
    if (outBounds != nullptr)
    {
        *outBounds = m_fieldTrailingBounds[index];
    }
    return true;
}

int Dialog::PrimaryIndex() const noexcept
{
    for (size_t i = 0; i < m_buttons.size(); ++i)
    {
        if (m_buttons[i].primary)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

} // namespace ui
