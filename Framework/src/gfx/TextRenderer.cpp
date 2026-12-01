#include "gfx/TextRenderer.h"

#include "core/Log.h"
#include "core/Text.h"
#include "gfx/UiRenderer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <vector>

namespace gfx
{
namespace
{
    constexpr int kAtlasWidth = 2048;
    constexpr int kAtlasHeight = 2048;
    constexpr int kAtlasPadding = 1;

    std::vector<uint32_t> DecodeUtf16(std::wstring_view text)
    {
        std::vector<uint32_t> codePoints;
        codePoints.reserve(text.size());

        for (size_t i = 0; i < text.size(); ++i)
        {
            uint32_t codePoint = static_cast<uint16_t>(text[i]);
            if (codePoint >= 0xD800 && codePoint <= 0xDBFF && i + 1 < text.size())
            {
                const uint32_t low = static_cast<uint16_t>(text[i + 1]);
                if (low >= 0xDC00 && low <= 0xDFFF)
                {
                    codePoint = 0x10000u + ((codePoint - 0xD800u) << 10) + (low - 0xDC00u);
                    ++i;
                }
            }
            codePoints.push_back(codePoint);
        }
        return codePoints;
    }

    uint32_t QuantizePixelSize(float pixels)
    {
        const long value = std::lround(static_cast<double>(pixels) * 64.0);
        return static_cast<uint32_t>(std::max<long>(value, 1));
    }
}

bool TextRenderer::Initialize(ID3D11Device* device, float dpiScale)
{
    if (device == nullptr)
    {
        return false;
    }

    m_dpiScale = dpiScale > 0.0f ? dpiScale : 1.0f;
    m_measureCache.clear();
    m_device = device;
    m_device->GetImmediateContext(&m_context);
    if (m_context == nullptr)
    {
        SLG_LOG_ERROR("TextRenderer: immediate context unavailable");
        return false;
    }

    HRESULT hr = DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(m_factory.GetAddressOf()));
    if (FAILED(hr) || m_factory == nullptr)
    {
        SLG_LOG_ERROR("DWriteCreateFactory failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    hr = m_factory->GetSystemFontCollection(&m_fontCollection, FALSE);
    if (FAILED(hr) || m_fontCollection == nullptr)
    {
        SLG_LOG_ERROR("system font collection unavailable (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    hr = m_factory.As(&m_factory2);
    if (FAILED(hr) || m_factory2 == nullptr)
    {
        SLG_LOG_WARN("IDWriteFactory2 unavailable, falling back to base glyph analysis");
    }

    return CreateAtlas();
}

void TextRenderer::Shutdown() noexcept
{
    m_measureCache.clear();
    m_glyphs.clear();
    m_fonts.clear();
    m_atlasView.Reset();
    m_atlas.Reset();
    m_fontCollection.Reset();
    m_factory2.Reset();
    m_factory.Reset();
    m_context.Reset();
    m_device.Reset();
    m_atlasWidth = 0;
    m_atlasHeight = 0;
    m_atlasX = 0;
    m_atlasY = 0;
    m_atlasRowHeight = 0;
}

void TextRenderer::SetDpiScale(float scale) noexcept
{
    const float next = scale > 0.0f ? scale : 1.0f;
    if (next != m_dpiScale)
    {
        m_dpiScale = next;
        // 度量按物理像素换算，DPI 变化后旧结果全部失效。
        m_measureCache.clear();
    }
}

bool TextRenderer::CreateAtlas()
{
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = kAtlasWidth;
    desc.Height = kAtlasHeight;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    HRESULT hr = m_device->CreateTexture2D(&desc, nullptr, &m_atlas);
    if (SUCCEEDED(hr))
    {
        hr = m_device->CreateShaderResourceView(m_atlas.Get(), nullptr, &m_atlasView);
    }
    if (FAILED(hr) || m_atlas == nullptr || m_atlasView == nullptr)
    {
        SLG_LOG_ERROR("glyph atlas creation failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    m_atlasWidth = kAtlasWidth;
    m_atlasHeight = kAtlasHeight;
    m_atlasX = 0;
    m_atlasY = 0;
    m_atlasRowHeight = 0;
    SLG_LOG_INFO("glyph atlas: {}x{} R8", m_atlasWidth, m_atlasHeight);
    return true;
}

TextRenderer::FontEntry* TextRenderer::GetFont(const TextStyle& style, uint32_t& fontId)
{
    const FontKey key{ style.family, style.weight };
    const auto found = m_fonts.find(key);
    if (found != m_fonts.end())
    {
        fontId = found->second->id;
        return found->second.get();
    }

    if (m_fontCollection->GetFontFamilyCount() == 0)
    {
        SLG_LOG_ERROR("font collection is empty");
        return nullptr;
    }

    UINT32 familyIndex = 0;
    BOOL familyExists = FALSE;
    m_fontCollection->FindFamilyName(key.family.c_str(), &familyIndex, &familyExists);
    if (!familyExists)
    {
        SLG_LOG_WARN("font family '{}' is unavailable, using a system default",
                    core::ToUtf8(style.family));
        const std::wstring fallback = L"Segoe UI";
        m_fontCollection->FindFamilyName(fallback.c_str(), &familyIndex, &familyExists);
        if (!familyExists)
        {
            familyIndex = 0;
        }
    }

    Microsoft::WRL::ComPtr<IDWriteFontFamily> family;
    Microsoft::WRL::ComPtr<IDWriteFont> font;
    Microsoft::WRL::ComPtr<IDWriteFontFace> face;

    HRESULT hr = m_fontCollection->GetFontFamily(familyIndex, &family);
    if (SUCCEEDED(hr) && family != nullptr)
    {
        const auto weight = static_cast<DWRITE_FONT_WEIGHT>(std::clamp(style.weight, 1, 999));
        hr = family->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL,
                                          DWRITE_FONT_STYLE_NORMAL, &font);
    }
    if (SUCCEEDED(hr) && font != nullptr)
    {
        hr = font->CreateFontFace(&face);
    }
    if (FAILED(hr) || face == nullptr)
    {
        SLG_LOG_ERROR("font face for '{}' (weight {}) is unavailable (0x{:08X})",
                     core::ToUtf8(style.family), style.weight, static_cast<unsigned>(hr));
        return nullptr;
    }

    auto entry = std::make_unique<FontEntry>();
    entry->id = static_cast<uint32_t>(m_fonts.size());
    entry->face = face;
    entry->face->GetMetrics(&entry->metrics);
    if (entry->metrics.designUnitsPerEm == 0)
    {
        SLG_LOG_ERROR("font '{}' reports zero design units", core::ToUtf8(style.family));
        return nullptr;
    }
    entry->unitsPerEm = static_cast<float>(entry->metrics.designUnitsPerEm);

    FontEntry* result = entry.get();
    m_fonts.emplace(key, std::move(entry));
    SLG_LOG_INFO("font loaded: '{}' weight {} ({} units per em)",
                core::ToUtf8(style.family), style.weight, result->metrics.designUnitsPerEm);

    fontId = result->id;
    return result;
}

float TextRenderer::Ascent(const TextStyle& style)
{
    uint32_t fontId = 0;
    const FontEntry* font = GetFont(style, fontId);
    if (font == nullptr)
    {
        return style.size * 0.8f * m_dpiScale;
    }
    return font->metrics.ascent / font->unitsPerEm * style.size * m_dpiScale;
}

float TextRenderer::Descent(const TextStyle& style)
{
    uint32_t fontId = 0;
    const FontEntry* font = GetFont(style, fontId);
    if (font == nullptr)
    {
        return style.size * 0.2f * m_dpiScale;
    }
    return font->metrics.descent / font->unitsPerEm * style.size * m_dpiScale;
}

float TextRenderer::LineHeight(const TextStyle& style)
{
    uint32_t fontId = 0;
    const FontEntry* font = GetFont(style, fontId);
    if (font == nullptr)
    {
        return style.size * m_dpiScale;
    }
    const float scale = style.size * m_dpiScale / font->unitsPerEm;
    return (font->metrics.ascent + font->metrics.descent + font->metrics.lineGap) * scale;
}

float TextRenderer::MeasureWidth(std::wstring_view text, const TextStyle& style)
{
    if (text.empty() || style.size <= 0.0f)
    {
        return 0.0f;
    }

    MeasureKey key;
    key.text.assign(text);
    key.family = style.family;
    key.size = style.size;
    key.dpi = m_dpiScale;
    key.weight = style.weight;
    if (const auto it = m_measureCache.find(key); it != m_measureCache.end())
    {
        return it->second;
    }

    uint32_t fontId = 0;
    const FontEntry* font = GetFont(style, fontId);
    if (font == nullptr)
    {
        return 0.0f;
    }

    const std::vector<uint32_t> codePoints = DecodeUtf16(text);
    if (codePoints.empty())
    {
        return 0.0f;
    }

    std::vector<UINT16> glyphIndices(codePoints.size(), 0);
    HRESULT hr = font->face->GetGlyphIndices(
        codePoints.data(), static_cast<UINT32>(codePoints.size()), glyphIndices.data());
    if (FAILED(hr))
    {
        return 0.0f;
    }

    std::vector<DWRITE_GLYPH_METRICS> metrics(codePoints.size());
    hr = font->face->GetDesignGlyphMetrics(
        glyphIndices.data(), static_cast<UINT16>(glyphIndices.size()), metrics.data(), FALSE);
    if (FAILED(hr))
    {
        return 0.0f;
    }

    // 字形按物理像素栅格化，度量也统一换算到像素，避免高 DPI 下字距偏小。
    const float emScale = style.size * m_dpiScale / font->unitsPerEm;
    float width = 0.0f;
    for (const DWRITE_GLYPH_METRICS& glyph : metrics)
    {
        width += glyph.advanceWidth * emScale;
    }

    // 行高、颜色等动态文本较多，缓存只做有界保留，满了整体丢弃即可。
    if (m_measureCache.size() >= kMeasureCacheLimit)
    {
        m_measureCache.clear();
    }
    m_measureCache.emplace(std::move(key), width);
    return width;
}

float TextRenderer::DrawText(UiRenderer& renderer, float x, float baselineY,
                             std::wstring_view text, const TextStyle& style)
{
    if (!IsReady() || text.empty() || style.size <= 0.0f)
    {
        return x;
    }

    uint32_t fontId = 0;
    const FontEntry* font = GetFont(style, fontId);
    if (font == nullptr)
    {
        return x;
    }

    const std::vector<uint32_t> codePoints = DecodeUtf16(text);
    if (codePoints.empty())
    {
        return x;
    }

    std::vector<UINT16> glyphIndices(codePoints.size(), 0);
    HRESULT hr = font->face->GetGlyphIndices(
        codePoints.data(), static_cast<UINT32>(codePoints.size()), glyphIndices.data());
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("GetGlyphIndices failed (0x{:08X})", static_cast<unsigned>(hr));
        return x;
    }

    std::vector<DWRITE_GLYPH_METRICS> metrics(codePoints.size());
    hr = font->face->GetDesignGlyphMetrics(
        glyphIndices.data(), static_cast<UINT16>(glyphIndices.size()), metrics.data(), FALSE);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("GetDesignGlyphMetrics failed (0x{:08X})", static_cast<unsigned>(hr));
        return x;
    }

    const float emScale = style.size * m_dpiScale / font->unitsPerEm;
    const float baseline = std::round(baselineY);
    float penX = x;

    for (size_t i = 0; i < glyphIndices.size(); ++i)
    {
        const UINT16 glyphIndex = glyphIndices[i];
        if (glyphIndex != 0)
        {
            const GlyphEntry* glyph = GetGlyph(fontId, font->face.Get(), glyphIndex, style.size);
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
                renderer.DrawTextureQuad(destination, uv, style.color, m_atlasView.Get());
            }
        }
        penX += metrics[i].advanceWidth * emScale;
    }

    return penX;
}

const TextRenderer::GlyphEntry* TextRenderer::GetGlyph(uint32_t fontId, IDWriteFontFace* face,
                                                       uint16_t glyphIndex, float emSize)
{
    const uint32_t sizeKey = QuantizePixelSize(emSize * m_dpiScale);
    const uint64_t key = (static_cast<uint64_t>(fontId) << 48) |
                         (static_cast<uint64_t>(glyphIndex) << 32) |
                         static_cast<uint64_t>(sizeKey);

    const auto found = m_glyphs.find(key);
    if (found != m_glyphs.end())
    {
        return &found->second;
    }

    DWRITE_GLYPH_RUN run{};
    run.fontFace = face;
    run.fontEmSize = emSize;
    run.glyphCount = 1;
    run.glyphIndices = &glyphIndex;
    run.bidiLevel = 0;
    run.isSideways = FALSE;

    Microsoft::WRL::ComPtr<IDWriteGlyphRunAnalysis> analysis;
    HRESULT hr = E_FAIL;
    if (m_factory2 != nullptr)
    {
        // DWrite 1.1 的分析接口按 96 DPI 解释 DIP，直接传像素字号与像素基线。
        run.fontEmSize = emSize * m_dpiScale;
        hr = m_factory2->CreateGlyphRunAnalysis(
            &run, nullptr, DWRITE_RENDERING_MODE_NATURAL, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
            0.0f, 0.0f, &analysis);
    }
    else
    {
        hr = m_factory->CreateGlyphRunAnalysis(
            &run, m_dpiScale, nullptr, DWRITE_RENDERING_MODE_NATURAL,
            DWRITE_MEASURING_MODE_NATURAL, 0.0f, 0.0f, &analysis);
    }
    if (FAILED(hr) || analysis == nullptr)
    {
        SLG_LOG_WARN("glyph analysis failed for glyph {} (0x{:08X})",
                    glyphIndex, static_cast<unsigned>(hr));
        return nullptr;
    }

    // 灰度抗锯齿对应 ALIASED_1x1（每像素一字节覆盖率），3x1 是 ClearType 专用格式。
    RECT bounds{};
    hr = analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &bounds);
    if (FAILED(hr))
    {
        SLG_LOG_WARN("glyph bounds unavailable for glyph {} (0x{:08X})",
                    glyphIndex, static_cast<unsigned>(hr));
        return nullptr;
    }

    GlyphEntry entry;
    entry.left = static_cast<int>(bounds.left);
    entry.top = static_cast<int>(bounds.top);
    entry.width = static_cast<int>(bounds.right - bounds.left);
    entry.height = static_cast<int>(bounds.bottom - bounds.top);

    if (entry.width <= 0 || entry.height <= 0)
    {
        const auto inserted = m_glyphs.emplace(key, entry);
        return &inserted.first->second;
    }

    int atlasX = 0;
    int atlasY = 0;
    if (!ReserveAtlasSpace(entry.width, entry.height, atlasX, atlasY))
    {
        if (!m_atlasFullReported)
        {
            m_atlasFullReported = true;
            SLG_LOG_WARN("glyph atlas is full; further glyphs are skipped");
        }
        return nullptr;
    }

    const size_t pixelCount = static_cast<size_t>(entry.width) * static_cast<size_t>(entry.height);
    std::vector<uint8_t> pixels(pixelCount);
    hr = analysis->CreateAlphaTexture(
        DWRITE_TEXTURE_ALIASED_1x1, &bounds, pixels.data(),
        static_cast<UINT32>(pixels.size()));
    if (FAILED(hr))
    {
        SLG_LOG_WARN("alpha texture for glyph {} failed (0x{:08X})",
                    glyphIndex, static_cast<unsigned>(hr));
        return nullptr;
    }

    D3D11_BOX box{};
    box.left = static_cast<UINT>(atlasX);
    box.top = static_cast<UINT>(atlasY);
    box.right = static_cast<UINT>(atlasX + entry.width);
    box.bottom = static_cast<UINT>(atlasY + entry.height);
    box.front = 0;
    box.back = 1;
    m_context->UpdateSubresource(
        m_atlas.Get(), 0, &box, pixels.data(), static_cast<UINT>(entry.width), 0);

    const float atlasWidth = static_cast<float>(m_atlasWidth);
    const float atlasHeight = static_cast<float>(m_atlasHeight);
    entry.u0 = static_cast<float>(atlasX) / atlasWidth;
    entry.v0 = static_cast<float>(atlasY) / atlasHeight;
    entry.u1 = static_cast<float>(atlasX + entry.width) / atlasWidth;
    entry.v1 = static_cast<float>(atlasY + entry.height) / atlasHeight;

    const auto inserted = m_glyphs.emplace(key, entry);
    return &inserted.first->second;
}

bool TextRenderer::ReserveAtlasSpace(int width, int height, int& outX, int& outY)
{
    if (width + kAtlasPadding > m_atlasWidth || height + kAtlasPadding > m_atlasHeight)
    {
        return false;
    }

    if (m_atlasX + width + kAtlasPadding > m_atlasWidth)
    {
        m_atlasX = 0;
        m_atlasY += m_atlasRowHeight + kAtlasPadding;
        m_atlasRowHeight = 0;
    }
    if (m_atlasY + height + kAtlasPadding > m_atlasHeight)
    {
        return false;
    }

    outX = m_atlasX;
    outY = m_atlasY;
    m_atlasX += width + kAtlasPadding;
    m_atlasRowHeight = std::max(m_atlasRowHeight, height);
    return true;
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

void TextRenderer::DrawTextLeft(UiRenderer& renderer, const Rect& bounds, float paddingLeft,
                                std::wstring_view text, const TextStyle& style)
{
    DrawText(renderer, bounds.left + paddingLeft, BaselineForVerticalCenter(bounds, style),
             text, style);
}

void TextRenderer::DrawTextClipped(UiRenderer& renderer, const Rect& bounds, float paddingLeft,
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

void TextRenderer::DrawTextRight(UiRenderer& renderer, const Rect& bounds, float paddingRight,
                                 std::wstring_view text, const TextStyle& style)
{
    const float width = MeasureWidth(text, style);
    DrawText(renderer, bounds.right - paddingRight - width,
             BaselineForVerticalCenter(bounds, style), text, style);
}

void TextRenderer::DrawTextCentered(UiRenderer& renderer, const Rect& bounds,
                                    std::wstring_view text, const TextStyle& style)
{
    const float width = MeasureWidth(text, style);
    DrawText(renderer, bounds.left + (bounds.Width() - width) * 0.5f,
             BaselineForVerticalCenter(bounds, style), text, style);
}

} // namespace gfx
