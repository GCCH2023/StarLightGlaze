#pragma once

#include "gfx/Types.h"
#include "ui/Widget.h"

#include <cstdint>
#include <functional>
#include <string>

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

class Tooltip final : public Widget
{
public:
    using TextResolver = std::function<std::wstring(WidgetId)>;

    struct Callbacks
    {
        std::function<void(uint32_t)> startTimer;
        std::function<void()> stopTimer;
        std::function<void()> invalidate;
    };

    void Configure(TextResolver textResolver, Callbacks callbacks);
    void Update(WidgetId target, float x, float y);
    void Reset();
    void OnTimer(bool suppressed);
    bool Visible() const noexcept { return m_visible; }
    void Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme,
              const gfx::Rect& clientBounds, float scale, bool suppressed) const;
    // Widget 统一事件签名：用绘制上下文里的客户区矩形，不做抑制判断。
    void Draw(const WidgetDrawContext& context) const override;

private:
    void StartTimer();
    void StopTimer();
    void RequestInvalidate() const;

    TextResolver m_textResolver;
    Callbacks m_callbacks;
    WidgetId m_target = kNoWidget;
    bool m_timerActive = false;
    bool m_visible = false;
    float m_x = 0.0f;
    float m_y = 0.0f;

    static constexpr uint32_t kDelayMs = 450;
};

} // namespace ui
