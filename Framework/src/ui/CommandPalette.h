#pragma once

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
}

namespace ui
{

struct Theme;

struct CommandPaletteItem
{
    int command = 0;
    std::wstring name;
    std::wstring shortcut;
    std::wstring category;
};

class CommandPalette final : public Widget, public TextInputTarget
{
public:
    struct Callbacks
    {
        std::function<std::vector<CommandPaletteItem>(std::wstring_view)> search;
        std::function<void(int)> execute;
        std::function<void()> queryChanged;
        std::function<void()> closed;
        std::function<void()> invalidate;
    };

    void Configure(Callbacks callbacks);

    void Open(float scale, const Theme& theme, gfx::ITextRenderer& text,
              const gfx::Rect& windowBounds);
    void Close();
    void Relayout(float scale, const Theme& theme, gfx::ITextRenderer& text,
                  const gfx::Rect& windowBounds);
    void RefreshResults();
    void SetCaretVisible(bool visible) noexcept { m_caretVisible = visible; }

    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput&) override {}
    void OnPointerCancel() override { PointerLeave(); }
    bool OnKey(const KeyInput& in) override;
    bool OnChar(wchar_t ch) override;
    void PointerLeave();
    void Draw(const WidgetDrawContext& context) const override;

    bool IsOpen() const noexcept { return m_open; }
    int RowCount() const noexcept { return static_cast<int>(m_items.size()); }
    int SelectedIndex() const noexcept { return m_selected; }
    int SelectedCommand() const noexcept;
    int VisibleRows() const noexcept { return m_visibleRows; }
    int ScrollIndex() const noexcept { return m_scroll; }

    TextField* QueryField() noexcept { return &m_query; }
    const TextField* QueryField() const noexcept { return &m_query; }
    const gfx::Rect& QueryBounds() const noexcept { return m_queryBounds; }
    bool IsOverQuery(float x, float y) const noexcept;
    // 浮层光标路由用：查询框内 IBeam，其余区域交给模态规则挡住下层。
    std::optional<CursorKind> PopupCursorAt(float x, float y) const noexcept
    {
        return IsOpen() && IsOverQuery(x, y)
                   ? std::optional<CursorKind>(CursorKind::IBeam)
                   : std::nullopt;
    }

    bool IsInputActive() const noexcept override { return m_open; }
    TextField* InputField() noexcept override { return &m_query; }
    const TextField* InputField() const noexcept override { return &m_query; }
    gfx::Rect InputBounds() const noexcept override { return m_queryBounds; }
    gfx::Rect InputCaretBounds() const override;
    bool BeginComposition() override;
    bool UpdateComposition(std::wstring_view composition) override;
    bool CommitComposition(std::wstring_view text) override;
    void ClearComposition() override;
    void OnTextChanged() override;
    bool ItemBounds(int index, gfx::Rect* outBounds) const;

    void MoveSelection(int delta);
    void Scroll(int steps) { MoveSelection(-steps); }

private:
    void ComputeGeometry(float scale, const Theme& theme, gfx::ITextRenderer& text,
                         const gfx::Rect& windowBounds);
    void EnsureVisible();
    gfx::Rect RowBounds(int visibleRow) const;
    int RowAt(float x, float y) const;
    void ExecuteSelected();
    void RequestInvalidate() const;

    Callbacks m_callbacks;
    mutable TextField m_query;
    std::vector<CommandPaletteItem> m_items;
    gfx::Rect m_windowBounds;
    gfx::Rect m_queryBounds;
    gfx::Rect m_listBounds;
    gfx::Rect m_footerBounds;
    const Theme* m_theme = nullptr;
    gfx::ITextRenderer* m_text = nullptr;
    int m_selected = 0;
    int m_scroll = 0;
    int m_hover = -1;
    int m_visibleRows = 0;
    float m_scale = 1.0f;
    bool m_open = false;
    bool m_caretVisible = false;
};

} // namespace ui
