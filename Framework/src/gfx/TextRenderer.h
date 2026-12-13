#pragma once

#include "gfx/FontRasterizer.h"
#include "gfx/GlyphAtlas.h"
#include "gfx/ITextRenderer.h"

#include <string>
#include <string_view>

struct ID3D11Device;

namespace gfx
{

class IRenderer;

// 文本渲染编排层：度量与字形位图来自 FontRasterizer，纹理与 UV 来自 GlyphAtlas。
class TextRenderer final : public ITextRenderer
{
public:
    TextRenderer() = default;
    TextRenderer(const TextRenderer&) = delete;
    TextRenderer& operator=(const TextRenderer&) = delete;

    bool Initialize(ID3D11Device* device, float dpiScale);
    void Shutdown() noexcept;

    // ---- ITextRenderer ----
    void SetDpiScale(float scale) override;
    float DpiScale() const override { return m_rasterizer.DpiScale(); }

    float Ascent(const TextStyle& style) override;
    float Descent(const TextStyle& style) override;
    float LineHeight(const TextStyle& style) override;
    float MeasureWidth(std::wstring_view text, const TextStyle& style) override;
    std::wstring FitText(std::wstring_view text, float maxWidth,
                         const TextStyle& style) override;

    float DrawText(IRenderer& renderer, float x, float baselineY, std::wstring_view text,
                   const TextStyle& style) override;
    void DrawTextLeft(IRenderer& renderer, const Rect& bounds, float paddingLeft,
                      std::wstring_view text, const TextStyle& style) override;
    void DrawTextClipped(IRenderer& renderer, const Rect& bounds, float paddingLeft,
                         std::wstring_view text, const TextStyle& style) override;
    void DrawTextRight(IRenderer& renderer, const Rect& bounds, float paddingRight,
                       std::wstring_view text, const TextStyle& style) override;
    void DrawTextCentered(IRenderer& renderer, const Rect& bounds, std::wstring_view text,
                          const TextStyle& style) override;

    bool IsReady() const override { return m_atlas.IsReady(); }

private:
    float BaselineForVerticalCenter(const Rect& bounds, const TextStyle& style);

    FontRasterizer m_rasterizer;
    GlyphAtlas m_atlas;
};

} // namespace gfx
