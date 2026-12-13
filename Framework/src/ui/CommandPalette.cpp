#include "ui/CommandPalette.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/Key.h"
#include "ui/LayoutMetrics.h"
#include "ui/TextEdit.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ui
{
namespace
{
    constexpr float kWidth = 560.0f;
    constexpr float kRowHeight = 30.0f;
    constexpr int kMaxVisibleRows = 9;
    constexpr float kHeaderHeight = 46.0f;
    constexpr float kFooterHeight = 26.0f;
    constexpr float kWindowMargin = 24.0f;
    constexpr float kRadius = 10.0f;

    bool IsModifier(unsigned key)
    {
        return key == key::Control || key == key::Shift || key == key::Alt ||
               key == key::LeftWindows || key == key::RightWindows;
    }
}

void CommandPalette::Configure(Callbacks callbacks)
{
    m_callbacks = std::move(callbacks);
}

void CommandPalette::Open(float scale, const Theme& theme, gfx::ITextRenderer& text,
                          const gfx::Rect& windowBounds)
{
    const bool wasOpen = m_open;
    m_open = true;
    m_query.Clear();
    m_query.ClearComposition();
    m_selected = 0;
    m_scroll = 0;
    m_hover = -1;
    m_caretVisible = true;
    m_theme = &theme;
    m_text = &text;
    m_scale = scale > 0.0f ? scale : 1.0f;
    m_windowBounds = windowBounds;
    RefreshResults();
    ComputeGeometry(m_scale, theme, text, windowBounds);
    if (!wasOpen)
    {
        RequestInvalidate();
    }
}

void CommandPalette::Close()
{
    const bool wasOpen = m_open;
    m_open = false;
    m_items.clear();
    m_query.ClearComposition();
    m_selected = 0;
    m_scroll = 0;
    m_hover = -1;
    m_visibleRows = 0;
    m_caretVisible = false;
    m_windowBounds = {};
    m_queryBounds = {};
    m_listBounds = {};
    m_footerBounds = {};
    SetBounds({});
    if (wasOpen)
    {
        if (m_callbacks.closed)
        {
            m_callbacks.closed();
        }
        RequestInvalidate();
    }
}

void CommandPalette::Relayout(float scale, const Theme& theme, gfx::ITextRenderer& text,
                              const gfx::Rect& windowBounds)
{
    if (!m_open)
    {
        return;
    }
    m_theme = &theme;
    m_text = &text;
    ComputeGeometry(scale, theme, text, windowBounds);
    RequestInvalidate();
}

void CommandPalette::RefreshResults()
{
    if (!m_open)
    {
        return;
    }
    m_items.clear();
    if (m_callbacks.search)
    {
        m_items = m_callbacks.search(m_query.Text());
    }
    m_selected = 0;
    m_scroll = 0;
    m_hover = -1;
    EnsureVisible();
    ComputeGeometry(m_scale, *m_theme, *m_text, m_windowBounds);
    RequestInvalidate();
}

void CommandPalette::ComputeGeometry(float scale, const Theme& theme,
                                     gfx::ITextRenderer& text,
                                     const gfx::Rect& windowBounds)
{
    m_scale = scale > 0.0f ? scale : 1.0f;
    m_windowBounds = windowBounds;
    m_theme = &theme;
    m_text = &text;

    const float availableWidth = std::max(160.0f * m_scale,
                                          windowBounds.Width() - 48.0f * m_scale);
    const float width = std::min(kWidth * m_scale, availableWidth);
    const float availableListHeight =
        std::max(0.0f, windowBounds.Height() - (kHeaderHeight + kFooterHeight) * m_scale -
                           48.0f * m_scale);
    const int rowsByHeight = std::max(
        1, static_cast<int>(std::floor(availableListHeight / (kRowHeight * m_scale))));
    const int desiredRows = std::clamp(RowCount(), 1, kMaxVisibleRows);
    m_visibleRows = std::min(desiredRows, rowsByHeight);
    const float height =
        (kHeaderHeight + kFooterHeight) * m_scale + kRowHeight * m_scale * m_visibleRows;
    const float left = windowBounds.left + (windowBounds.Width() - width) * 0.5f;
    const float top = std::max(windowBounds.top + kWindowMargin * m_scale,
                               windowBounds.top + windowBounds.Height() * 0.14f);
    const float maxTop = std::max(windowBounds.top + kWindowMargin * m_scale,
                                  windowBounds.bottom - kWindowMargin * m_scale - height);
    const float panelTop = std::min(top, maxTop);
    m_bounds = { left, panelTop, left + width, panelTop + height };
    m_queryBounds = { m_bounds.left + 12.0f * m_scale,
                      m_bounds.top + 8.0f * m_scale,
                      m_bounds.right - 12.0f * m_scale,
                      m_bounds.top + 38.0f * m_scale };
    m_listBounds = { m_bounds.left + 6.0f * m_scale,
                     m_bounds.top + kHeaderHeight * m_scale,
                     m_bounds.right - 6.0f * m_scale,
                     m_bounds.top + kHeaderHeight * m_scale +
                         kRowHeight * m_scale * m_visibleRows };
    m_footerBounds = { m_bounds.left + 12.0f * m_scale,
                       m_bounds.bottom - 24.0f * m_scale,
                       m_bounds.right - 12.0f * m_scale,
                       m_bounds.bottom - 4.0f * m_scale };
    EnsureVisible();
}

void CommandPalette::EnsureVisible()
{
    const int count = RowCount();
    if (count == 0 || m_visibleRows <= 0)
    {
        m_selected = 0;
        m_scroll = 0;
        return;
    }
    m_selected = std::clamp(m_selected, 0, count - 1);
    const int maxScroll = std::max(0, count - m_visibleRows);
    m_scroll = std::clamp(m_scroll, 0, maxScroll);
    if (m_selected < m_scroll)
    {
        m_scroll = m_selected;
    }
    else if (m_selected >= m_scroll + m_visibleRows)
    {
        m_scroll = m_selected - m_visibleRows + 1;
    }
}

gfx::Rect CommandPalette::RowBounds(int visibleRow) const
{
    const float top = m_listBounds.top + visibleRow * kRowHeight * m_scale;
    return { m_listBounds.left, top, m_listBounds.right, top + kRowHeight * m_scale };
}

int CommandPalette::RowAt(float x, float y) const
{
    if (m_listBounds.IsEmpty() || !m_listBounds.Contains(x, y))
    {
        return -1;
    }
    const int visible = static_cast<int>((y - m_listBounds.top) / (kRowHeight * m_scale));
    if (visible < 0 || visible >= m_visibleRows)
    {
        return -1;
    }
    const int index = m_scroll + visible;
    return index < RowCount() ? index : -1;
}

bool CommandPalette::ItemBounds(int index, gfx::Rect* outBounds) const
{
    if (outBounds == nullptr || index < m_scroll || index >= m_scroll + m_visibleRows ||
        index < 0 || index >= RowCount())
    {
        return false;
    }
    *outBounds = RowBounds(index - m_scroll);
    return true;
}

bool CommandPalette::IsOverQuery(float x, float y) const noexcept
{
    return m_open && !m_queryBounds.IsEmpty() && m_queryBounds.Contains(x, y);
}

int CommandPalette::SelectedCommand() const noexcept
{
    if (m_selected < 0 || m_selected >= RowCount())
    {
        return 0;
    }
    return m_items[static_cast<size_t>(m_selected)].command;
}

void CommandPalette::MoveSelection(int delta)
{
    if (!m_open || RowCount() == 0 || delta == 0)
    {
        return;
    }
    const int next = std::clamp(m_selected + delta, 0, RowCount() - 1);
    if (next == m_selected)
    {
        return;
    }
    m_selected = next;
    EnsureVisible();
    RequestInvalidate();
}

bool CommandPalette::OnPointerDown(const PointerInput& in)
{
    if (!m_open)
    {
        return false;
    }
    if (!m_bounds.Contains(in.x, in.y))
    {
        Close();
        return true;
    }
    if (IsOverQuery(in.x, in.y))
    {
        m_query.PlaceCaretAt(in.x - m_queryBounds.left -
                                 ui::layout::kTextFieldInset * m_scale,
                             *m_text, m_theme->bodyStyle);
        RequestInvalidate();
        return true;
    }
    const int row = RowAt(in.x, in.y);
    if (row >= 0)
    {
        m_selected = row;
        ExecuteSelected();
    }
    return true;
}

bool CommandPalette::OnPointerMove(const PointerInput& in)
{
    if (!m_open)
    {
        return false;
    }
    const int next = RowAt(in.x, in.y);
    if (next != m_hover)
    {
        m_hover = next;
        RequestInvalidate();
    }
    return true;
}

void CommandPalette::PointerLeave()
{
    if (m_hover != -1)
    {
        m_hover = -1;
        RequestInvalidate();
    }
}

bool CommandPalette::OnKey(const KeyInput& in)
{
    if (!m_open)
    {
        return false;
    }
    switch (in.key)
    {
    case key::Escape:
        Close();
        return true;
    case key::Enter:
        ExecuteSelected();
        return true;
    case key::Up:
        MoveSelection(-1);
        return true;
    case key::Down:
        MoveSelection(1);
        return true;
    case key::PageUp:
        MoveSelection(-std::max(1, m_visibleRows));
        return true;
    case key::PageDown:
        MoveSelection(std::max(1, m_visibleRows));
        return true;
    case key::Tab:
        return true;
    default:
        break;
    }

    if (in.key == L'P' && in.control && in.shift)
    {
        return false;
    }
    const ui::TextEditResult edit =
        ui::HandleTextFieldKey(m_query, in.key, in.shift, in.control);
    if (edit.handled)
    {
        if (edit.changed)
        {
            RefreshResults();
            if (m_callbacks.queryChanged)
            {
                m_callbacks.queryChanged();
            }
        }
        else
        {
            RequestInvalidate();
        }
        return true;
    }
    return !IsModifier(in.key);
}

gfx::Rect CommandPalette::InputCaretBounds() const
{
    if (!m_open || m_theme == nullptr || m_text == nullptr)
    {
        return {};
    }
    return TextFieldCaretBounds(*m_text, m_query, m_queryBounds, m_scale, *m_theme);
}

bool CommandPalette::BeginComposition()
{
    if (!m_open)
    {
        return false;
    }
    m_query.BeginComposition();
    return true;
}

bool CommandPalette::UpdateComposition(std::wstring_view composition)
{
    if (!m_open)
    {
        return false;
    }
    m_query.UpdateComposition(composition);
    return true;
}

bool CommandPalette::CommitComposition(std::wstring_view text)
{
    if (!m_open)
    {
        return false;
    }
    const bool changed = m_query.CommitComposition(text);
    if (changed)
    {
        OnTextChanged();
    }
    return changed;
}

void CommandPalette::ClearComposition()
{
    m_query.ClearComposition();
}

void CommandPalette::OnTextChanged()
{
    RefreshResults();
    if (m_callbacks.queryChanged)
    {
        m_callbacks.queryChanged();
    }
    RequestInvalidate();
}

bool CommandPalette::OnChar(wchar_t ch)
{
    if (!m_open)
    {
        return false;
    }
    if (ch == L'\t')
    {
        return true;
    }
    if (ch < 0x20 || ch == 0x7F)
    {
        return false;
    }
    if (m_query.Insert(ch))
    {
        RefreshResults();
        if (m_callbacks.queryChanged)
        {
            m_callbacks.queryChanged();
        }
    }
    return true;
}

void CommandPalette::ExecuteSelected()
{
    if (m_selected < 0 || m_selected >= RowCount())
    {
        return;
    }
    const int command = m_items[static_cast<size_t>(m_selected)].command;
    Close();
    if (m_callbacks.execute)
    {
        m_callbacks.execute(command);
    }
}

void CommandPalette::RequestInvalidate() const
{
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

void CommandPalette::Draw(const WidgetDrawContext& context) const
{
    if (!m_open || m_bounds.IsEmpty())
    {
        return;
    }

    gfx::IRenderer& renderer = context.renderer;
    gfx::ITextRenderer& text = context.text;
    const Theme& theme = context.theme;
    const float scale = m_scale;
    const float radius = kRadius * scale;

    renderer.FillRect(m_windowBounds, { 0.0f, 0.0f, 0.0f, 0.42f });
    renderer.FillRoundedRect(
        { m_bounds.left - 6.0f * scale, m_bounds.top - 6.0f * scale,
          m_bounds.right + 6.0f * scale, m_bounds.bottom + 10.0f * scale },
        radius + 6.0f * scale, { 0.0f, 0.0f, 0.0f, 0.45f });
    renderer.FillRoundedRect(m_bounds, radius, theme.menuBackground);
    renderer.StrokeRoundedRect(m_bounds, radius, std::max(1.0f, scale), theme.border);

    ui::DrawTextField(renderer, text, m_query, m_queryBounds, scale, true, m_caretVisible,
                      theme);
    if (m_query.Text().empty())
    {
        gfx::TextStyle hint = theme.bodyStyle;
        hint.color = theme.textSecondary;
        hint.color.a = 0.65f;
        text.DrawTextLeft(renderer, m_queryBounds, 10.0f * scale, L"输入命令名称…", hint);
    }

    const float separator = m_bounds.top + kHeaderHeight * scale;
    renderer.FillRect({ m_bounds.left + 1.0f, separator, m_bounds.right - 1.0f,
                        separator + std::max(1.0f, scale) },
                      theme.border);

    renderer.PushClip(m_listBounds);
    if (RowCount() == 0)
    {
        gfx::TextStyle empty = theme.bodyStyle;
        empty.color = theme.textSecondary;
        text.DrawTextLeft(renderer, RowBounds(0), 12.0f * scale, L"无匹配命令", empty);
    }

    const int visible = std::min(m_visibleRows, RowCount());
    for (int i = 0; i < visible; ++i)
    {
        const int index = m_scroll + i;
        const CommandPaletteItem& item = m_items[static_cast<size_t>(index)];
        const gfx::Rect row = RowBounds(i);
        const bool selected = index == m_selected;
        const bool hot = index == m_hover;
        if (selected)
        {
            renderer.FillRoundedRect(row, 5.0f * scale, theme.controlHover);
            renderer.FillRoundedRect({ row.left + 2.0f * scale, row.top + 7.0f * scale,
                                       row.left + 5.0f * scale, row.bottom - 7.0f * scale },
                                     2.0f * scale, theme.accent);
        }
        else if (hot)
        {
            renderer.FillRoundedRect(row, 5.0f * scale, theme.accentSoft);
        }

        gfx::TextStyle nameStyle = theme.bodyStyle;
        nameStyle.color = selected ? theme.textPrimary : theme.textSecondary;
        nameStyle.color.a = selected ? 1.0f : 0.92f;
        text.DrawTextLeft(renderer, row, 12.0f * scale, item.name, nameStyle);

        float rightPad = 12.0f * scale;
        if (!item.shortcut.empty())
        {
            gfx::TextStyle keyStyle = theme.captionStyle;
            keyStyle.color = theme.textSecondary;
            text.DrawTextRight(renderer, row, rightPad, item.shortcut, keyStyle);
            rightPad += text.MeasureWidth(item.shortcut, keyStyle) + 12.0f * scale;
        }
        if (!item.category.empty())
        {
            gfx::TextStyle categoryStyle = theme.captionStyle;
            categoryStyle.color = theme.textSecondary;
            categoryStyle.color.a = 0.55f;
            text.DrawTextRight(renderer, row, rightPad, item.category, categoryStyle);
        }
    }
    renderer.PopClip();

    gfx::TextStyle footerStyle = theme.captionStyle;
    footerStyle.color = theme.textSecondary;
    footerStyle.color.a = 0.7f;
    text.DrawTextCentered(renderer, m_footerBounds, L"↑↓ 选择    Enter 执行    Esc 关闭",
                          footerStyle);
}

} // namespace ui
