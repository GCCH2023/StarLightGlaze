#pragma once

#include "gfx/Types.h"
#include "ui/Area.h"
#include "ui/DragSession.h"
#include "ui/Widget.h"

#include <functional>
#include <utility>

namespace gfx
{
class IRenderer;
class UiRenderer;
}

namespace ui
{

struct Theme;

class Splitter final : public Widget
{
public:
    struct Callbacks
    {
        std::function<void(const SplitHandle&)> started;
        std::function<void()> moved;
        std::function<void(bool committed)> finished;
        std::function<void()> invalidate;
    };

    void Configure(Callbacks callbacks) { m_callbacks = std::move(callbacks); }
    void Attach(Area& root) noexcept;
    bool IsDragging() const noexcept { return m_drag.IsDragging(); }

    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput& in) override;
    void OnPointerCancel() override;
    void PointerLeave();

    CursorKind CursorAt(float x, float y) const override;
    void Draw(gfx::IRenderer& renderer, const Theme& theme, float scale) const;
    void Draw(const WidgetDrawContext& context) const override;

private:
    SplitHandle HitAt(float x, float y) const;
    void Finish(bool committed);
    void Invalidate() const;

    Area* m_root = nullptr;
    SplitHandle m_hover;
    SplitHandle m_active;
    DragSession m_drag;
    Callbacks m_callbacks;

    static constexpr float kGrab = 4.0f;
    static constexpr float kMinExtent = 96.0f;
};

} // namespace ui
