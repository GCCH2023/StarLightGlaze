#pragma once

#include "gfx/Types.h"
#include "ui/Input.h"
#include "ui/TabBar.h"
#include "ui/Widget.h"

#include <functional>
#include <utility>

namespace ui
{

struct Theme;

class DocumentTabs final : public Widget
{
public:
    struct Callbacks
    {
        std::function<void(int)> activated;
        std::function<void(int)> closeRequested;
        std::function<void(int, float, float)> contextRequested;
        std::function<void(bool)> capture;
        std::function<void()> invalidate;
    };

    void Configure(WidgetId tabBase, WidgetId closeBase, Callbacks callbacks);
    void SetItems(std::vector<TabItem> items);
    int Count() const noexcept { return m_tabs.Count(); }
    bool IsPressed() const noexcept { return m_pressed != kNoWidget; }
    void SetSelected(int index);
    void SetMinTabWidth(float width);
    void Layout(const gfx::Rect& bounds, float scale);

    WidgetId TabId(int index) const;
    WidgetId CloseId(int index) const;
    int TabIndex(WidgetId id) const;
    int CloseIndex(WidgetId id) const;
    gfx::Rect TabBounds(int index) const { return m_tabs.TabBounds(index); }
    gfx::Rect CloseBounds(int index) const { return m_tabs.CloseBounds(index); }

    WidgetId HitTest(float x, float y, const UiState&) const noexcept override;
    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput& in) override;
    void OnPointerCancel() override;
    void Draw(const WidgetDrawContext& context) const override;

private:
    WidgetId HitAt(float x, float y) const noexcept;
    void CancelPress();
    void Invalidate() const;

    TabBar m_tabs;
    Callbacks m_callbacks;
    WidgetId m_tabBase = kNoWidget;
    WidgetId m_closeBase = kNoWidget;
    WidgetId m_pressed = kNoWidget;
    float m_minTabWidth = 0.0f;
    float m_scale = 1.0f;
};

} // namespace ui
