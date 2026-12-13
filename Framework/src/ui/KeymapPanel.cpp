#include "ui/KeymapPanel.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/Key.h"
#include "ui/LayoutMetrics.h"
#include "ui/Theme.h"

#include <algorithm>
#include <format>
#include <utility>

namespace ui
{
namespace
{

constexpr float kPanelWidth = 640.0f;
constexpr float kPanelMinWidth = 320.0f;
constexpr float kHeaderHeight = 106.0f;
constexpr float kFooterHeight = 34.0f;
constexpr float kTabTop = 72.0f;
constexpr float kTabRowHeight = 26.0f;
constexpr float kTabWidth = 200.0f;
constexpr float kRowHeight = 28.0f;
constexpr float kRowInset = 8.0f;
constexpr float kPanelMargin = 16.0f;
constexpr float kResetButtonWidth = 132.0f;
constexpr int kMinVisibleRows = 4;
constexpr int kMaxVisibleRows = 12;
constexpr int kWheelRows = 3;

} // namespace

void KeymapPanel::Configure(Callbacks callbacks)
{
    m_callbacks = std::move(callbacks);
}

void KeymapPanel::Open(const Theme& theme, gfx::ITextRenderer& text)
{
    m_open = true;
    m_theme = &theme;
    m_text = &text;
    m_capture = false;
    m_caretVisible = true;
    m_field.ClearComposition();
    m_field.Clear();
    m_field.SetMaxLength(48);
    if (m_tabs.Count() == 0)
    {
        m_tabs.SetItems({ { L"全部", true }, { L"已修改", true } });
    }
    SetBounds(PanelBounds());
    LayoutTabs();
    m_selected = 0;
    m_scroll = 0;
    m_hover = -1;
    m_tabHover = -1;
    m_resetHover = false;
    m_status.clear();
    m_statusError = false;
    RefreshRows();
    RequestInvalidate();
}

void KeymapPanel::Close()
{
    if (!m_open)
    {
        return;
    }
    m_open = false;
    m_capture = false;
    m_caretVisible = false;
    m_hover = -1;
    m_tabHover = -1;
    m_resetHover = false;
    m_status.clear();
    m_statusError = false;
    m_field.ClearComposition();
    m_field.Clear();
    m_rows.clear();
    m_selected = 0;
    m_scroll = 0;
    m_theme = nullptr;
    m_text = nullptr;
    SetBounds({});
    RequestInvalidate();
}

void KeymapPanel::Toggle(const Theme& theme, gfx::ITextRenderer& text)
{
    if (m_open)
    {
        Close();
    }
    else
    {
        Open(theme, text);
    }
}

void KeymapPanel::SelectTab(int index)
{
    if (!m_open || index < 0 || index >= m_tabs.Count() || index == m_tabs.Selected() ||
        !m_tabs.Items()[static_cast<size_t>(index)].enabled)
    {
        return;
    }
    m_tabs.SetSelected(index);
    m_field.ClearComposition();
    m_capture = false;
    m_selected = 0;
    m_scroll = 0;
    m_hover = -1;
    SetStatus(L"", false);
    RefreshRows();
    RequestInvalidate();
}

void KeymapPanel::LayoutTabs()
{
    m_tabs.Layout(TabRowBounds(), m_scale > 0.0f ? m_scale : 1.0f);
}

void KeymapPanel::SetViewport(int clientWidth, int clientHeight, float scale)
{
    const int width = std::max(0, clientWidth);
    const int height = std::max(0, clientHeight);
    const float nextScale = scale > 0.0f ? scale : 1.0f;
    if (width == m_clientWidth && height == m_clientHeight && nextScale == m_scale)
    {
        return;
    }
    m_clientWidth = width;
    m_clientHeight = height;
    m_scale = nextScale;
    SetBounds(PanelBounds());
    if (m_open)
    {
        EnsureVisible();
        LayoutTabs();
    }
    RequestInvalidate();
}

void KeymapPanel::RefreshRows()
{
    m_rows.clear();
    if (m_open && m_callbacks.search)
    {
        m_rows = m_callbacks.search(m_field.Text());
        if (m_tabs.Selected() == 1)
        {
            std::erase_if(m_rows, [](const KeymapRow& row) { return !row.modified; });
        }
    }

    const int count = RowCount();
    m_selected = count == 0 ? 0 : std::clamp(m_selected, 0, count - 1);
    m_scroll = count == 0 ? 0 : std::clamp(m_scroll, 0, count - 1);
    EnsureVisible();
    m_hover = -1;
    RequestInvalidate();
}

void KeymapPanel::EnsureVisible()
{
    const int count = RowCount();
    if (count == 0)
    {
        m_scroll = 0;
        m_selected = 0;
        return;
    }
    const int visible = std::max(1, VisibleRows());
    m_selected = std::clamp(m_selected, 0, count - 1);
    m_scroll = std::clamp(m_scroll, 0, std::max(0, count - visible));
    if (m_selected < m_scroll)
    {
        m_scroll = m_selected;
    }
    else if (m_selected >= m_scroll + visible)
    {
        m_scroll = m_selected - visible + 1;
    }
}

void KeymapPanel::MoveSelection(int delta)
{
    const int count = RowCount();
    if (count == 0 || delta == 0)
    {
        return;
    }
    m_selected = std::clamp(m_selected + delta, 0, count - 1);
    EnsureVisible();
}

const KeymapRow* KeymapPanel::Selected() const
{
    if (m_selected < 0 || m_selected >= RowCount())
    {
        return nullptr;
    }
    return &m_rows[static_cast<size_t>(m_selected)];
}

void KeymapPanel::BeginCapture()
{
    if (Selected() == nullptr)
    {
        return;
    }
    m_field.ClearComposition();
    m_capture = true;
    SetStatus(L"", false);
}

void KeymapPanel::SetStatus(std::wstring text, bool error)
{
    m_status = std::move(text);
    m_statusError = error;
}

void KeymapPanel::NotifyChanged()
{
    if (m_callbacks.changed)
    {
        m_callbacks.changed();
    }
}

void KeymapPanel::ApplyChord(const ui::KeyChord& chord)
{
    const KeymapRow* row = Selected();
    if (row == nullptr || !chord.Bound() || !m_callbacks.apply)
    {
        return;
    }
    ApplyEditResult(m_callbacks.apply(row->id, chord));
}

void KeymapPanel::ClearSelected()
{
    const KeymapRow* row = Selected();
    if (row == nullptr || !m_callbacks.clear)
    {
        return;
    }
    ApplyEditResult(m_callbacks.clear(row->id));
}

void KeymapPanel::ResetSelected()
{
    const KeymapRow* row = Selected();
    if (row == nullptr || !m_callbacks.reset)
    {
        return;
    }
    ApplyEditResult(m_callbacks.reset(row->id));
}

void KeymapPanel::ResetAll()
{
    if (!m_callbacks.resetAll)
    {
        return;
    }
    ApplyEditResult(m_callbacks.resetAll());
}

void KeymapPanel::ApplyEditResult(const KeymapEditResult& result)
{
    if (result.changed)
    {
        m_capture = false;
        RefreshRows();
        NotifyChanged();
    }
    SetStatus(result.message, result.error);
    RequestInvalidate();
}

bool KeymapPanel::OnPointerDown(const PointerInput& in)
{
    if (!m_open || in.action != PointerAction::Down ||
        (in.button != PointerButton::Left && in.button != PointerButton::Right))
    {
        return false;
    }
    const bool handled = HandleMouse(in.x, in.y, in.button == PointerButton::Left,
                                     in.button == PointerButton::Right);
    if (handled)
    {
        RequestInvalidate();
    }
    return handled;
}

bool KeymapPanel::OnPointerMove(const PointerInput& in)
{
    if (!m_open)
    {
        return false;
    }
    if (in.wheelDelta != 0.0f)
    {
        Scroll(static_cast<int>(in.wheelDelta));
        return true;
    }
    const bool handled = HandleMouse(in.x, in.y, false, false);
    if (handled)
    {
        RequestInvalidate();
    }
    return handled;
}

bool KeymapPanel::OnKey(const KeyInput& in)
{
    const bool handled = HandleKey(in);
    if (handled)
    {
        RequestInvalidate();
    }
    return handled;
}

bool KeymapPanel::OnChar(wchar_t ch)
{
    const bool handled = HandleChar(ch);
    if (handled)
    {
        RequestInvalidate();
    }
    return handled;
}

void KeymapPanel::PointerLeave()
{
    if (m_hover == -1 && m_tabHover == -1 && !m_resetHover)
    {
        return;
    }
    m_hover = -1;
    m_tabHover = -1;
    m_resetHover = false;
    RequestInvalidate();
}

bool KeymapPanel::HandleKey(const ui::KeyInput& in)
{
    if (!m_open)
    {
        return false;
    }

    const unsigned key = in.key;
    const bool ctrl = in.control;
    const bool shift = in.shift;
    const bool alt = in.alt;
    const bool modifier = key == ui::key::Shift || key == ui::key::Control ||
                          key == ui::key::Alt || key == ui::key::LeftShift ||
                          key == ui::key::RightShift || key == ui::key::LeftControl ||
                          key == ui::key::RightControl || key == ui::key::LeftAlt ||
                          key == ui::key::RightAlt || key == ui::key::LeftWindows ||
                          key == ui::key::RightWindows;

    if (m_capture)
    {
        if (key == ui::key::Escape)
        {
            m_capture = false;
            SetStatus(L"已取消改绑", false);
            return true;
        }
        if (modifier)
        {
            // 等真正的主键；只按修饰键不算一个组合。
            return true;
        }
        ui::KeyChord chord;
        chord.key = key;
        chord.ctrl = ctrl;
        chord.shift = shift;
        chord.alt = alt;
        ApplyChord(chord);
        return true;
    }

    // Ctrl+Tab / Ctrl+Shift+Tab 在页签间切换，检索框不占用这两个组合。
    if (ctrl && key == ui::key::Tab)
    {
        const int count = m_tabs.Count();
        if (count > 0)
        {
            SelectTab((m_tabs.Selected() + (shift ? count - 1 : 1)) % count);
        }
        return true;
    }

    switch (key)
    {
    case ui::key::Escape:
        Close();
        return true;
    case ui::key::Up:
        MoveSelection(-1);
        return true;
    case ui::key::Down:
        MoveSelection(1);
        return true;
    case ui::key::PageUp:
        MoveSelection(-VisibleRows());
        return true;
    case ui::key::PageDown:
        MoveSelection(VisibleRows());
        return true;
    case ui::key::Enter:
        BeginCapture();
        return true;
    case ui::key::Delete:
        // 检索框里有内容时优先删字，清空后才用于解除绑定。
        if (m_field.Text().empty())
        {
            ClearSelected();
        }
        else if (m_field.DeleteForward())
        {
            m_selected = 0;
            m_scroll = 0;
            RefreshRows();
        }
        return true;
    case ui::key::Home:
        m_field.SetCaret(0, shift);
        return true;
    case ui::key::End:
        m_field.SetCaret(m_field.Length(), shift);
        return true;
    case ui::key::Left:
        m_field.MoveCaret(-1, shift);
        return true;
    case ui::key::Right:
        m_field.MoveCaret(1, shift);
        return true;
    case ui::key::Backspace:
        if (m_field.Backspace())
        {
            m_selected = 0;
            m_scroll = 0;
            RefreshRows();
        }
        return true;
    default:
        break;
    }

    // 打开本面板的组合再按一次交回快捷键层，由它关闭面板。
    if (m_callbacks.isToggleChord)
    {
        ui::KeyChord pressed;
        pressed.key = key;
        pressed.ctrl = ctrl;
        pressed.shift = shift;
        pressed.alt = alt;
        if (m_callbacks.isToggleChord(pressed))
        {
            return false;
        }
    }
    // 其余按键（含单独的修饰键）全部吞掉：面板是模态的，
    // 不能让 Alt 去激活菜单栏，也不能在设置界面上误触工具切换。
    return true;
}

bool KeymapPanel::HandleChar(wchar_t ch)
{
    if (!m_open)
    {
        return false;
    }
    if (m_capture)
    {
        // 捕获期间的字符输入不落到检索框。
        return true;
    }
    if (ch == L'\t')
    {
        return true;
    }
    if (ch < 0x20 || ch == 0x7F)
    {
        return false;
    }
    if (m_field.Insert(ch))
    {
        OnFilterChanged();
    }
    return true;
}

gfx::Rect KeymapPanel::InputBounds() const noexcept
{
    return IsInputActive() ? FilterRect() : gfx::Rect{};
}

gfx::Rect KeymapPanel::InputCaretBounds() const
{
    if (!IsInputActive() || m_theme == nullptr || m_text == nullptr)
    {
        return {};
    }
    return TextFieldCaretBounds(*m_text, m_field, FilterRect(), m_scale, *m_theme);
}

bool KeymapPanel::BeginComposition()
{
    if (!IsInputActive())
    {
        return false;
    }
    m_field.BeginComposition();
    return true;
}

bool KeymapPanel::UpdateComposition(std::wstring_view composition)
{
    if (!IsInputActive())
    {
        return false;
    }
    m_field.UpdateComposition(composition);
    return true;
}

bool KeymapPanel::CommitComposition(std::wstring_view text)
{
    if (!IsInputActive())
    {
        return false;
    }
    const bool changed = m_field.CommitComposition(text);
    if (changed)
    {
        OnTextChanged();
    }
    return changed;
}

void KeymapPanel::ClearComposition()
{
    m_field.ClearComposition();
    RequestInvalidate();
}

void KeymapPanel::OnTextChanged()
{
    OnFilterChanged();
    RequestInvalidate();
}

void KeymapPanel::OnFilterChanged()
{
    if (!m_open || m_capture)
    {
        return;
    }
    m_selected = 0;
    m_scroll = 0;
    RefreshRows();
    RequestInvalidate();
}

bool KeymapPanel::HandleMouse(float x, float y, bool click, bool rightClick)
{
    if (!m_open)
    {
        return false;
    }

    const gfx::Rect panel = PanelBounds();
    const bool inside = panel.Contains(x, y);

    if (rightClick)
    {
        if (!inside)
        {
            Close();
            return true;
        }
        const int index = RowAt(x, y);
        if (index >= 0)
        {
            m_selected = index;
            EnsureVisible();
            ResetSelected();
        }
        return true;
    }

    if (click)
    {
        if (!inside)
        {
            Close();
            return true;
        }
        LayoutTabs();
        if (const int tab = m_tabs.HitTestEnabled(x, y); tab >= 0)
        {
            SelectTab(tab);
            return true;
        }
        if (HitResetAll(x, y))
        {
            ResetAll();
            return true;
        }
        if (HitFilter(x, y))
        {
            m_capture = false;
            if (m_text != nullptr && m_theme != nullptr)
            {
                const gfx::Rect field = FilterBounds();
                m_field.PlaceCaretAt(x - field.left -
                                         ui::layout::kTextFieldInset * m_scale,
                                     *m_text, m_theme->bodyStyle);
            }
            return true;
        }
        const int index = RowAt(x, y);
        if (index >= 0)
        {
            m_selected = index;
            EnsureVisible();
            BeginCapture();
        }
        return true;
    }

    const int index = RowAt(x, y);
    if (index != m_hover || HitResetAll(x, y) != m_resetHover)
    {
        m_hover = index;
        m_resetHover = HitResetAll(x, y);
    }

    LayoutTabs();
    const int tabHover = m_tabs.HitTestEnabled(x, y);
    if (tabHover != m_tabHover)
    {
        m_tabHover = tabHover;
    }
    return true;
}

void KeymapPanel::Scroll(int steps)
{
    if (!m_open || steps == 0)
    {
        return;
    }
    const int count = RowCount();
    const int visible = std::max(1, VisibleRows());
    const int maxScroll = std::max(0, count - visible);
    m_scroll = std::clamp(m_scroll - steps * kWheelRows, 0, maxScroll);
    if (count > 0)
    {
        m_selected = std::clamp(m_selected, m_scroll, std::min(count - 1, m_scroll + visible - 1));
    }
    RequestInvalidate();
}

int KeymapPanel::VisibleRows() const
{
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    const float usable = static_cast<float>(m_clientHeight) -
                         (kHeaderHeight + kFooterHeight + 2.0f * kPanelMargin) * scale;
    const int rows = static_cast<int>(usable / (kRowHeight * scale));
    return std::clamp(rows, kMinVisibleRows, kMaxVisibleRows);
}

gfx::Rect KeymapPanel::PanelBounds() const
{
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    const float clientWidth = static_cast<float>(m_clientWidth);
    const float clientHeight = static_cast<float>(m_clientHeight);
    if (clientWidth <= 0.0f || clientHeight <= 0.0f)
    {
        return {};
    }

    const float width = std::max(kPanelMinWidth * scale,
                                 std::min(kPanelWidth * scale, clientWidth - 48.0f * scale));
    const float rows = static_cast<float>(VisibleRows());
    const float height = (kHeaderHeight + rows * kRowHeight + kFooterHeight) * scale;
    const float left = (clientWidth - width) * 0.5f;
    const float margin = kPanelMargin * scale;
    const float top = std::clamp((clientHeight - height) * 0.5f, margin,
                                 std::max(margin, clientHeight - height - margin));
    return { left, top, left + width, top + height };
}

gfx::Rect KeymapPanel::ListBounds() const
{
    const gfx::Rect panel = PanelBounds();
    if (panel.IsEmpty())
    {
        return {};
    }
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    return { panel.left + kRowInset * scale, panel.top + kHeaderHeight * scale,
             panel.right - kRowInset * scale, panel.bottom - kFooterHeight * scale };
}

gfx::Rect KeymapPanel::VisibleRowBounds(int visibleRow) const
{
    const gfx::Rect list = ListBounds();
    if (list.IsEmpty())
    {
        return {};
    }
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    const float top = list.top + static_cast<float>(visibleRow) * kRowHeight * scale;
    return { list.left, top, list.right, top + kRowHeight * scale };
}

gfx::Rect KeymapPanel::FilterRect() const
{
    return m_open ? FilterBounds() : gfx::Rect{};
}

gfx::Rect KeymapPanel::FilterBounds() const
{
    const gfx::Rect panel = PanelBounds();
    if (panel.IsEmpty())
    {
        return {};
    }
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    return { panel.left + 16.0f * scale, panel.top + 38.0f * scale,
             panel.right - 16.0f * scale, panel.top + 66.0f * scale };
}

gfx::Rect KeymapPanel::TabRowBounds() const
{
    const gfx::Rect panel = PanelBounds();
    if (panel.IsEmpty())
    {
        return {};
    }
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    return { panel.left + 16.0f * scale, panel.top + kTabTop * scale,
             panel.left + (16.0f + kTabWidth) * scale,
             panel.top + (kTabTop + kTabRowHeight) * scale };
}

gfx::Rect KeymapPanel::ResetAllBounds() const
{
    const gfx::Rect panel = PanelBounds();
    if (panel.IsEmpty())
    {
        return {};
    }
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    return { panel.right - 16.0f * scale - kResetButtonWidth * scale,
             panel.bottom - 28.0f * scale, panel.right - 16.0f * scale,
             panel.bottom - 8.0f * scale };
}

int KeymapPanel::RowAt(float x, float y) const
{
    const gfx::Rect list = ListBounds();
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    if (list.IsEmpty() || !list.Contains(x, y))
    {
        return -1;
    }
    const int visible = static_cast<int>((y - list.top) / (kRowHeight * scale));
    if (visible < 0 || visible >= VisibleRows())
    {
        return -1;
    }
    const int index = m_scroll + visible;
    return index < RowCount() ? index : -1;
}

bool KeymapPanel::HitFilter(float x, float y) const
{
    const gfx::Rect field = FilterBounds();
    return !field.IsEmpty() && field.Contains(x, y);
}

bool KeymapPanel::HitResetAll(float x, float y) const
{
    const gfx::Rect button = ResetAllBounds();
    return !button.IsEmpty() && button.Contains(x, y);
}

bool KeymapPanel::ItemBounds(int index, gfx::Rect* outBounds) const
{
    if (outBounds == nullptr || index < m_scroll || index >= m_scroll + VisibleRows() ||
        index < 0 || index >= RowCount())
    {
        return false;
    }
    *outBounds = VisibleRowBounds(index - m_scroll);
    return true;
}

void KeymapPanel::Draw(const WidgetDrawContext& context) const
{
    if (!m_open)
    {
        return;
    }
    (void)context.state;
    gfx::IRenderer& ui = context.renderer;
    gfx::ITextRenderer& text = context.text;
    const Theme& theme = context.theme;

    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    const gfx::Rect panel = PanelBounds();
    if (panel.IsEmpty())
    {
        return;
    }

    // 压暗背景，让浮层成为唯一焦点。
    ui.FillRect({ 0.0f, 0.0f, static_cast<float>(m_clientWidth),
                  static_cast<float>(m_clientHeight) },
                { 0.0f, 0.0f, 0.0f, 0.42f });

    const float radius = 10.0f * scale;
    ui.FillRoundedRect({ panel.left - 6.0f * scale, panel.top - 6.0f * scale,
                         panel.right + 6.0f * scale, panel.bottom + 10.0f * scale },
                       radius + 6.0f * scale, { 0.0f, 0.0f, 0.0f, 0.45f });
    ui.FillRoundedRect(panel, radius, theme.menuBackground);
    ui.StrokeRoundedRect(panel, radius, std::max(1.0f, scale), theme.border);

    const gfx::Rect title{ panel.left + 16.0f * scale, panel.top + 8.0f * scale,
                           panel.right - 16.0f * scale, panel.top + 32.0f * scale };
    text.DrawTextLeft(ui, title, 0.0f, L"键盘快捷键", theme.titleStyle);

    const std::wstring count = std::format(L"{} 条命令", RowCount());
    gfx::TextStyle caption = theme.captionStyle;
    caption.color = theme.textSecondary;
    caption.color.a = 0.7f;
    text.DrawTextRight(ui, title, 0.0f, count, caption);

    const gfx::Rect field = FilterBounds();
    ui::DrawTextField(ui, text, m_field, field, scale, true, m_caretVisible, theme);
    if (m_field.Text().empty())
    {
        gfx::TextStyle hint = theme.bodyStyle;
        hint.color = theme.textSecondary;
        hint.color.a = 0.6f;
        text.DrawTextLeft(ui, field, 10.0f * scale, L"搜索命令或分类…", hint);
    }

    m_tabs.Draw(ui, text, theme, m_tabHover);

    const float separator = panel.top + (kHeaderHeight - 4.0f) * scale;
    ui.FillRect({ panel.left + 1.0f, separator, panel.right - 1.0f,
                  separator + std::max(1.0f, scale) },
                theme.border);

    const gfx::Rect list = ListBounds();
    ui.PushClip(list);

    if (RowCount() == 0)
    {
        gfx::TextStyle empty = theme.bodyStyle;
        empty.color = theme.textSecondary;
        text.DrawTextLeft(ui, VisibleRowBounds(0), 14.0f * scale, L"无匹配命令", empty);
    }

    const int visible = VisibleRows();
    for (int i = 0; i < visible; ++i)
    {
        const int index = m_scroll + i;
        if (index >= RowCount())
        {
            break;
        }
        const KeymapRow& rowInfo = m_rows[static_cast<size_t>(index)];

        const gfx::Rect row = VisibleRowBounds(i);
        const gfx::Rect box{ row.left + 2.0f * scale, row.top + 1.0f * scale,
                             row.right - 2.0f * scale, row.bottom - 1.0f * scale };
        const bool selected = index == m_selected;
        const bool hot = index == m_hover;

        if (selected)
        {
            ui.FillRoundedRect(box, 5.0f * scale, theme.controlHover);
            ui.FillRoundedRect({ box.left + 2.0f * scale, box.top + 6.0f * scale,
                                 box.left + 5.0f * scale, box.bottom - 6.0f * scale },
                               2.0f * scale, theme.accent);
        }
        else if (hot)
        {
            ui.FillRoundedRect(box, 5.0f * scale, theme.accentSoft);
        }

        gfx::TextStyle nameStyle = theme.bodyStyle;
        nameStyle.color = selected ? theme.textPrimary : theme.textSecondary;
        text.DrawTextLeft(ui, row, 16.0f * scale, rowInfo.name, nameStyle);

        const std::wstring& label = rowInfo.shortcut;
        if (m_capture && selected)
        {
            gfx::TextStyle capture = theme.captionStyle;
            capture.color = theme.accent;
            text.DrawTextRight(ui, row, 16.0f * scale, L"按下新键…（Esc 取消）", capture);
            ui.StrokeRoundedRect(box, 5.0f * scale, std::max(1.0f, scale), theme.accent);
        }
        else if (!label.empty())
        {
            gfx::TextStyle keyStyle = theme.captionStyle;
            keyStyle.color = theme.textSecondary;
            const float width = text.MeasureWidth(label, keyStyle);
            const gfx::Rect pill{ row.right - 16.0f * scale - width - 14.0f * scale,
                                  row.top + 5.0f * scale,
                                  row.right - 16.0f * scale, row.bottom - 5.0f * scale };
            ui.FillRoundedRect(pill, 4.0f * scale, theme.panelRaised);
            text.DrawTextCentered(ui, pill, label, keyStyle);
        }
        else
        {
            gfx::TextStyle unbound = theme.captionStyle;
            unbound.color = theme.textSecondary;
            unbound.color.a = 0.55f;
            text.DrawTextRight(ui, row, 16.0f * scale, L"未绑定", unbound);
        }
    }

    ui.PopClip();

    const float footerLine = panel.bottom - kFooterHeight * scale;
    ui.FillRect({ panel.left + 1.0f, footerLine, panel.right - 1.0f,
                  footerLine + std::max(1.0f, scale) },
                theme.border);

    const gfx::Rect reset = ResetAllBounds();
    ui.FillRoundedRect(reset, 5.0f * scale,
                       m_resetHover ? theme.controlHover : theme.panelRaised);
    ui.StrokeRoundedRect(reset, 5.0f * scale, std::max(1.0f, scale), theme.border);
    gfx::TextStyle buttonStyle = theme.captionStyle;
    buttonStyle.color = theme.textSecondary;
    text.DrawTextCentered(ui, reset, L"全部恢复默认", buttonStyle);

    const gfx::Rect status{ panel.left + 16.0f * scale, footerLine,
                            reset.left - 12.0f * scale, panel.bottom };
    if (m_status.empty())
    {
        gfx::TextStyle hint = theme.captionStyle;
        hint.color = theme.textSecondary;
        hint.color.a = 0.7f;
        text.DrawTextLeft(ui, status, 0.0f, L"↑↓ 选择    Enter 改绑    Del 清除    右键恢复默认",
                          hint);
    }
    else
    {
        gfx::TextStyle style = theme.captionStyle;
        style.color = m_statusError ? theme.danger : theme.textSecondary;
        text.DrawTextLeft(ui, status, 0.0f, m_status, style);
    }
}

void KeymapPanel::RequestInvalidate() const
{
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

} // namespace ui
