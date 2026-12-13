#pragma once

#include "gfx/Types.h"
#include "ui/Shortcut.h"
#include "ui/TabBar.h"
#include "ui/TextField.h"
#include "ui/TextInputTarget.h"
#include "ui/Widget.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gfx
{
class ITextRenderer;
class TextRenderer;
class UiRenderer;
}

namespace ui
{

struct Theme;

struct KeymapRow
{
    int id = 0;
    std::wstring name;
    std::wstring shortcut;
    bool modified = false;
};

struct KeymapEditResult
{
    bool changed = false;
    bool error = false;
    std::wstring message;
};

// 快捷键设置浮层：列表、捕获改绑、检索与滚动状态由控件自己维护。
class KeymapPanel final : public Widget, public TextInputTarget
{
public:
    struct Callbacks
    {
        std::function<std::vector<KeymapRow>(std::wstring_view)> search;
        std::function<KeymapEditResult(int, const KeyChord&)> apply;
        std::function<KeymapEditResult(int)> clear;
        std::function<KeymapEditResult(int)> reset;
        std::function<KeymapEditResult()> resetAll;
        std::function<bool(const KeyChord&)> isToggleChord;
        std::function<void()> changed;
        std::function<void()> invalidate;
    };

    void Configure(Callbacks callbacks);

    void Open(const Theme& theme, gfx::ITextRenderer& text);
    void Close();
    void Toggle(const Theme& theme, gfx::ITextRenderer& text);

    void SetViewport(int clientWidth, int clientHeight, float scale);
    void SetCaretVisible(bool visible) noexcept { m_caretVisible = visible; }
    bool IsOverFilter(float x, float y) const { return HitFilter(x, y); }
    // 浮层光标路由用：过滤框内 IBeam，其余区域交给模态规则挡住下层。
    std::optional<CursorKind> PopupCursorAt(float x, float y) const
    {
        return IsOpen() && IsOverFilter(x, y)
                   ? std::optional<CursorKind>(CursorKind::IBeam)
                   : std::nullopt;
    }

    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    bool OnKey(const KeyInput& in) override;
    bool OnChar(wchar_t ch) override;
    void Draw(const WidgetDrawContext& context) const override;
    void PointerLeave();

    void Scroll(int steps);

    TextField* FilterField() noexcept { return m_open && !m_capture ? &m_field : nullptr; }
    const TextField* FilterField() const noexcept
    {
        return m_open && !m_capture ? &m_field : nullptr;
    }
    gfx::Rect FilterRect() const;
    void OnFilterChanged();

    bool IsInputActive() const noexcept override { return m_open && !m_capture; }
    TextField* InputField() noexcept override { return FilterField(); }
    const TextField* InputField() const noexcept override { return FilterField(); }
    gfx::Rect InputBounds() const noexcept override;
    gfx::Rect InputCaretBounds() const override;
    bool BeginComposition() override;
    bool UpdateComposition(std::wstring_view composition) override;
    bool CommitComposition(std::wstring_view text) override;
    void ClearComposition() override;
    void OnTextChanged() override;

    int TabCount() const noexcept { return m_tabs.Count(); }
    int SelectedTab() const noexcept { return m_tabs.Selected(); }
    void SelectTab(int index);

    int RowCount() const noexcept { return static_cast<int>(m_rows.size()); }
    int SelectedIndex() const noexcept { return m_selected; }
    const KeymapRow* Selected() const;
    const std::wstring& Status() const noexcept { return m_status; }
    bool StatusIsError() const noexcept { return m_statusError; }
    bool ItemBounds(int index, gfx::Rect* outBounds) const;

    bool IsOpen() const noexcept { return m_open; }
    bool IsCapturing() const noexcept { return m_capture; }

private:
    bool HandleKey(const ui::KeyInput& in);
    bool HandleChar(wchar_t ch);
    bool HandleMouse(float x, float y, bool click, bool rightClick);
    void RefreshRows();
    void EnsureVisible();
    void MoveSelection(int delta);
    void BeginCapture();
    void ApplyChord(const ui::KeyChord& chord);
    void ClearSelected();
    void ResetSelected();
    void ResetAll();
    void ApplyEditResult(const KeymapEditResult& result);
    void SetStatus(std::wstring text, bool error);
    void NotifyChanged();
    void RequestInvalidate() const;

    int VisibleRows() const;
    gfx::Rect PanelBounds() const;
    gfx::Rect ListBounds() const;
    gfx::Rect VisibleRowBounds(int visibleRow) const;
    gfx::Rect FilterBounds() const;
    gfx::Rect TabRowBounds() const;
    void LayoutTabs();
    gfx::Rect ResetAllBounds() const;
    int RowAt(float x, float y) const;
    bool HitFilter(float x, float y) const;
    bool HitResetAll(float x, float y) const;

    Callbacks m_callbacks;
    bool m_open = false;
    bool m_capture = false;
    bool m_caretVisible = false;
    mutable TextField m_field;
    TabBar m_tabs;
    std::vector<KeymapRow> m_rows;
    int m_selected = 0;
    int m_scroll = 0;
    int m_hover = -1;
    int m_tabHover = -1;
    bool m_resetHover = false;
    std::wstring m_status;
    bool m_statusError = false;

    gfx::ITextRenderer* m_text = nullptr;
    const Theme* m_theme = nullptr;

    int m_clientWidth = 0;
    int m_clientHeight = 0;
    float m_scale = 1.0f;
};

} // namespace ui
