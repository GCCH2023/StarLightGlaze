#pragma once

#include "gfx/Types.h"
#include "ui/Menu.h"
#include "ui/Widget.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gfx
{
class IRenderer;
class ITextRenderer;
class TextRenderer;
class UiRenderer;
}

namespace ui
{

struct Theme;

enum class ComboInputResult
{
    Ignore,
    Handled,
};

// 下拉选择控件：展示当前选项，展开列表复用 MenuPopup。
class ComboBox : public Widget
{
public:
    struct Callbacks
    {
        std::function<void(int)> select;
        std::function<void(bool)> capture;
        std::function<void()> invalidate;
    };

    void Configure(Callbacks callbacks);

    void SetItems(std::vector<std::wstring> items);
    void SetSelected(int index);
    int Selected() const noexcept { return m_selected; }
    std::wstring_view SelectedText() const noexcept;

    // control 为行内控件矩形；弹层与其左对齐、至少同宽。
    void Open(const gfx::Rect& control, float scale, const Theme& theme,
              gfx::ITextRenderer& text, const gfx::Rect& windowBounds);
    void Close();

    ComboInputResult PointerDown(float x, float y);
    ComboInputResult PointerMove(float x, float y);
    ComboInputResult PointerUp(float x, float y);
    void PointerLeave();
    void OnPointerCancel();
    ComboInputResult HandleKey(unsigned key);
    void ScrollByItems(int items);

    void Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme) const;
    // Widget 统一事件签名：绘制转发到上面的实现。
    void Draw(const WidgetDrawContext& context) const override;
    CursorKind CursorAt(float x, float y) const override;
    // 浮层光标路由用：只在展开弹层内认领，未认领返回 nullopt。
    std::optional<CursorKind> PopupCursorAt(float x, float y) const;

    bool IsOpen() const noexcept { return m_open; }
    int HoveredItem() const noexcept { return m_hoveredItem; }
    bool HasPointerCapture() const noexcept { return m_pressedItem >= 0; }
    const gfx::Rect& PopupBounds() const noexcept { return m_popup.Bounds(); }
    bool PopupCanScroll() const noexcept { return m_popup.CanScroll(); }
    float PopupScroll() const noexcept { return m_popup.Scroll(); }
    bool PopupItemBounds(int index, gfx::Rect* bounds) const
    {
        return m_popup.ItemBounds(index, bounds);
    }

private:
    int HitTestItem(float x, float y) const { return m_popup.HitTestItem(x, y); }
    void RequestInvalidate() const;
    void ReleaseCapture();
    void SelectAndClose(int index);
    void MoveHover(int direction);

    Callbacks m_callbacks;
    std::vector<std::wstring> m_items;
    int m_selected = 0;
    int m_hoveredItem = -1;
    int m_pressedItem = -1;
    bool m_open = false;
    MenuPopup m_popup;
};

} // namespace ui
