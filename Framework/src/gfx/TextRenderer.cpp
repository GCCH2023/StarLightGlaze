#include "gfx/TextRenderer.h"

#include "gfx/IRenderer.h"

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace gfx
{

bool TextRenderer::Initialize(ID3D11Device* device, float dpiScale)
{
    if (device == nullptr)
    {
        return false;
    }
    if (!m_rasterizer.Initialize(dpiScale))
    {
        return false;
    }
    return m_atlas.Initialize(device);
}

void TextRenderer::Shutdown() noexcept
{
    m_atlas.Shutdown();
    m_rasterizer.Shutdown();
}

void TextRenderer::SetDpiScale(float scale)
{
    m_rasterizer.SetDpiScale(scale);
}

float TextRenderer::Ascent(const TextStyle& style)
{
    return m_rasterizer.Ascent(style);
}

float TextRenderer::Descent(const TextStyle& style)
{
    return m_rasterizer.Descent(style);
}

float TextRenderer::LineHeight(const TextStyle& style)
{
    return m_rasterizer.LineHeight(style);
}

float TextRenderer::MeasureWidth(std::wstring_view text, const TextStyle& style)
{
    return m_rasterizer.MeasureWidth(text, style);
}

float TextRenderer::DrawText(IRenderer& renderer, float x, float baselineY,
                             std::wstring_view text, const TextStyle& style)
{
    if (!IsReady() || text.empty() || style.size <= 0.0f)
    {
        return x;
    }

    uint32_t fontId = 0;
    if (!m_rasterizer.FontFor(style, fontId))
    {
        return x;
    }

    std::vector<uint16_t> glyphIndices;
    std::vector<float> advances;
    if (!m_rasterizer.ShapeText(text, fontId, style, glyphIndices, advances))
    {
        return x;
    }

    const uint32_t sizeKey = GlyphAtlas::SizeKey(style.size * m_rasterizer.DpiScale());
    const float baseline = std::round(baselineY);
    float penX = x;

    for (size_t i = 0; i < glyphIndices.size(); ++i)
    {
        const uint16_t glyphIndex = glyphIndices[i];
        if (glyphIndex != 0)
        {
            const GlyphEntry* glyph = m_atlas.Find(fontId, glyphIndex, sizeKey);
            if (glyph == nullptr)
            {
                GlyphBitmap bitmap;
                if (m_rasterizer.RasterizeGlyph(fontId, glyphIndex, style.size, bitmap))
                {
                    glyph = m_atlas.Add(fontId, glyphIndex, sizeKey, bitmap);
                }
            }
            if (glyph != nullptr && glyph->width > 0 && glyph->height > 0)
            {
                const float glyphX = std::round(penX) + static_cast<float>(glyph->left);
                const float glyphY = baseline + static_cast<float>(glyph->top);
                const Rect destination{
                    glyphX,
                    glyphY,
                    glyphX + static_cast<float>(glyph->width),
                    glyphY + static_cast<float>(glyph->height),
                };
                const Rect uv{ glyph->u0, glyph->v0, glyph->u1, glyph->v1 };
                renderer.DrawMaskQuad(destination, uv, style.color, m_atlas.Handle());
            }
        }
        penX += advances[i];
    }

    return penX;
}

float TextRenderer::BaselineForVerticalCenter(const Rect& bounds, const TextStyle& style)
{
    return bounds.top + (bounds.Height() + Ascent(style) - Descent(style)) * 0.5f;
}

std::wstring TextRenderer::FitText(std::wstring_view text, float maxWidth,
                                   const TextStyle& style)
{
    if (text.empty() || maxWidth <= 0.0f)
    {
        return {};
    }
    if (MeasureWidth(text, style) <= maxWidth)
    {
        return std::wstring(text);
    }

    const std::wstring ellipsis(1, L'\u2026');
    if (MeasureWidth(ellipsis, style) > maxWidth)
    {
        return {};
    }

    // 截断位置必须落在 UTF-16 码点边界，避免把代理对切成两半。
    const auto boundary = [&](std::size_t length) -> std::size_t
    {
        if (length > 0 && length < text.size() && text[length - 1] >= 0xD800 &&
            text[length - 1] <= 0xDBFF && text[length] >= 0xDC00 && text[length] <= 0xDFFF)
        {
            return length - 1;
        }
        return length;
    };
    const auto fitted = [&](std::size_t length)
    {
        std::wstring result(text.substr(0, boundary(length)));
        result += ellipsis;
        return result;
    };

    std::size_t low = 0;
    std::size_t high = text.size();
    while (low < high)
    {
        const std::size_t mid = low + (high - low + 1) / 2;
        if (MeasureWidth(fitted(mid), style) <= maxWidth)
        {
            low = mid;
        }
        else
        {
            high = mid - 1;
        }
    }
    return fitted(low);
}

void TextRenderer::DrawTextLeft(IRenderer& renderer, const Rect& bounds, float paddingLeft,
                                std::wstring_view text, const TextStyle& style)
{
    DrawText(renderer, bounds.left + paddingLeft, BaselineForVerticalCenter(bounds, style),
             text, style);
}

void TextRenderer::DrawTextClipped(IRenderer& renderer, const Rect& bounds, float paddingLeft,
                                   std::wstring_view text, const TextStyle& style)
{
    const float available = bounds.Width() - paddingLeft;
    if (available <= 0.0f || text.empty())
    {
        return;
    }
    const std::wstring fitted = FitText(text, available, style);
    if (fitted.empty())
    {
        return;
    }
    DrawText(renderer, bounds.left + paddingLeft, BaselineForVerticalCenter(bounds, style),
             fitted, style);
}

void TextRenderer::DrawTextRight(IRenderer& renderer, const Rect& bounds, float paddingRight,
                                 std::wstring_view text, const TextStyle& style)
{
    const float width = MeasureWidth(text, style);
    DrawText(renderer, bounds.right - paddingRight - width,
             BaselineForVerticalCenter(bounds, style), text, style);
}

void TextRenderer::DrawTextCentered(IRenderer& renderer, const Rect& bounds,
                                    std::wstring_view text, const TextStyle& style)
{
    const float width = MeasureWidth(text, style);
    DrawText(renderer, bounds.left + (bounds.Width() - width) * 0.5f,
             BaselineForVerticalCenter(bounds, style), text, style);
}

} // namespace gfx
