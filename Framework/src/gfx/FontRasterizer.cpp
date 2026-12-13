#include "gfx/FontRasterizer.h"

#include "core/Log.h"
#include "core/Text.h"

#include <dwrite_2.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>

namespace gfx
{
namespace
{
    struct FontKey
    {
        std::wstring family;
        int weight = 400;

        bool operator==(const FontKey& other) const noexcept
        {
            return weight == other.weight && family == other.family;
        }
    };

    struct FontKeyHash
    {
        size_t operator()(const FontKey& key) const noexcept
        {
            return std::hash<std::wstring>{}(key.family) ^
                   (static_cast<size_t>(key.weight) * 131u);
        }
    };

    struct FontEntry
    {
        uint32_t id = 0;
        Microsoft::WRL::ComPtr<IDWriteFontFace> face;
        DWRITE_FONT_METRICS metrics{};
        float unitsPerEm = 0.0f;
    };

    struct MeasureKey
    {
        std::wstring text;
        std::wstring family;
        float size = 0.0f;
        float dpi = 0.0f;
        int weight = 400;

        bool operator==(const MeasureKey& other) const noexcept
        {
            return weight == other.weight && size == other.size && dpi == other.dpi &&
                   text == other.text && family == other.family;
        }
    };

    struct MeasureKeyHash
    {
        size_t operator()(const MeasureKey& key) const noexcept
        {
            size_t h = std::hash<std::wstring>{}(key.text);
            h ^= std::hash<std::wstring>{}(key.family) + 0x9e3779b9u + (h << 6) + (h >> 2);
            h ^= static_cast<size_t>(key.weight) * 131u;
            h ^= static_cast<size_t>(key.size * 1000.0f) * 17u;
            h ^= static_cast<size_t>(key.dpi * 1000.0f) * 29u;
            return h;
        }
    };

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
}

struct FontRasterizer::Impl
{
    Microsoft::WRL::ComPtr<IDWriteFactory> factory;
    Microsoft::WRL::ComPtr<IDWriteFactory2> factory2;
    Microsoft::WRL::ComPtr<IDWriteFontCollection> fontCollection;

    std::unordered_map<FontKey, std::unique_ptr<FontEntry>, FontKeyHash> fonts;
    // 按 fontId 直接索引：id 就是插入顺序，图集 key 依赖它保持稳定。
    std::vector<FontEntry*> fontsById;
    // 文本测量缓存：控件每帧都会量同一批字符串，命中后跳过字形解析与两次临时分配。
    std::unordered_map<MeasureKey, float, MeasureKeyHash> measureCache;
    static constexpr size_t kMeasureCacheLimit = 4096;

    float dpiScale = 1.0f;

    FontEntry* GetFont(const TextStyle& style, uint32_t& fontId);
};

FontRasterizer::FontRasterizer() : m_impl(std::make_unique<Impl>())
{
}

FontRasterizer::~FontRasterizer() = default;

bool FontRasterizer::Initialize(float dpiScale)
{
    m_impl->dpiScale = dpiScale > 0.0f ? dpiScale : 1.0f;
    m_impl->measureCache.clear();

    HRESULT hr = DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(m_impl->factory.GetAddressOf()));
    if (FAILED(hr) || m_impl->factory == nullptr)
    {
        SLG_LOG_ERROR("DWriteCreateFactory failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    hr = m_impl->factory->GetSystemFontCollection(&m_impl->fontCollection, FALSE);
    if (FAILED(hr) || m_impl->fontCollection == nullptr)
    {
        SLG_LOG_ERROR("system font collection unavailable (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    hr = m_impl->factory.As(&m_impl->factory2);
    if (FAILED(hr) || m_impl->factory2 == nullptr)
    {
        SLG_LOG_WARN("IDWriteFactory2 unavailable, falling back to base glyph analysis");
    }

    return true;
}

void FontRasterizer::Shutdown() noexcept
{
    m_impl->measureCache.clear();
    m_impl->fontsById.clear();
    m_impl->fonts.clear();
    m_impl->fontCollection.Reset();
    m_impl->factory2.Reset();
    m_impl->factory.Reset();
}

void FontRasterizer::SetDpiScale(float scale)
{
    const float next = scale > 0.0f ? scale : 1.0f;
    if (next != m_impl->dpiScale)
    {
        m_impl->dpiScale = next;
        // 度量按物理像素换算，DPI 变化后旧结果全部失效。
        m_impl->measureCache.clear();
    }
}

float FontRasterizer::DpiScale() const noexcept
{
    return m_impl->dpiScale;
}

FontEntry* FontRasterizer::Impl::GetFont(const TextStyle& style, uint32_t& fontId)
{
    const FontKey key{ style.family, style.weight };
    const auto found = fonts.find(key);
    if (found != fonts.end())
    {
        fontId = found->second->id;
        return found->second.get();
    }

    if (fontCollection->GetFontFamilyCount() == 0)
    {
        SLG_LOG_ERROR("font collection is empty");
        return nullptr;
    }

    UINT32 familyIndex = 0;
    BOOL familyExists = FALSE;
    fontCollection->FindFamilyName(key.family.c_str(), &familyIndex, &familyExists);
    if (!familyExists)
    {
        SLG_LOG_WARN("font family '{}' is unavailable, using a system default",
                     core::ToUtf8(style.family));
        const std::wstring fallback = L"Segoe UI";
        fontCollection->FindFamilyName(fallback.c_str(), &familyIndex, &familyExists);
        if (!familyExists)
        {
            familyIndex = 0;
        }
    }

    Microsoft::WRL::ComPtr<IDWriteFontFamily> family;
    Microsoft::WRL::ComPtr<IDWriteFont> font;
    Microsoft::WRL::ComPtr<IDWriteFontFace> face;

    HRESULT hr = fontCollection->GetFontFamily(familyIndex, &family);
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
    entry->id = static_cast<uint32_t>(fonts.size());
    entry->face = face;
    entry->face->GetMetrics(&entry->metrics);
    if (entry->metrics.designUnitsPerEm == 0)
    {
        SLG_LOG_ERROR("font '{}' reports zero design units", core::ToUtf8(style.family));
        return nullptr;
    }
    entry->unitsPerEm = static_cast<float>(entry->metrics.designUnitsPerEm);

    FontEntry* result = entry.get();
    fonts.emplace(key, std::move(entry));
    fontsById.push_back(result);
    SLG_LOG_INFO("font loaded: '{}' weight {} ({} units per em)",
                 core::ToUtf8(style.family), style.weight, result->metrics.designUnitsPerEm);

    fontId = result->id;
    return result;
}

bool FontRasterizer::FontFor(const TextStyle& style, uint32_t& fontId)
{
    return m_impl->GetFont(style, fontId) != nullptr;
}

float FontRasterizer::Ascent(const TextStyle& style)
{
    uint32_t fontId = 0;
    const FontEntry* font = m_impl->GetFont(style, fontId);
    if (font == nullptr)
    {
        return style.size * 0.8f * m_impl->dpiScale;
    }
    return font->metrics.ascent / font->unitsPerEm * style.size * m_impl->dpiScale;
}

float FontRasterizer::Descent(const TextStyle& style)
{
    uint32_t fontId = 0;
    const FontEntry* font = m_impl->GetFont(style, fontId);
    if (font == nullptr)
    {
        return style.size * 0.2f * m_impl->dpiScale;
    }
    return font->metrics.descent / font->unitsPerEm * style.size * m_impl->dpiScale;
}

float FontRasterizer::LineHeight(const TextStyle& style)
{
    uint32_t fontId = 0;
    const FontEntry* font = m_impl->GetFont(style, fontId);
    if (font == nullptr)
    {
        return style.size * m_impl->dpiScale;
    }
    const float scale = style.size * m_impl->dpiScale / font->unitsPerEm;
    return (font->metrics.ascent + font->metrics.descent + font->metrics.lineGap) * scale;
}

float FontRasterizer::MeasureWidth(std::wstring_view text, const TextStyle& style)
{
    if (text.empty() || style.size <= 0.0f)
    {
        return 0.0f;
    }

    MeasureKey key;
    key.text.assign(text);
    key.family = style.family;
    key.size = style.size;
    key.dpi = m_impl->dpiScale;
    key.weight = style.weight;
    if (const auto it = m_impl->measureCache.find(key); it != m_impl->measureCache.end())
    {
        return it->second;
    }

    uint32_t fontId = 0;
    const FontEntry* font = m_impl->GetFont(style, fontId);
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
    const float emScale = style.size * m_impl->dpiScale / font->unitsPerEm;
    float width = 0.0f;
    for (const DWRITE_GLYPH_METRICS& glyph : metrics)
    {
        width += glyph.advanceWidth * emScale;
    }

    // 行高、颜色等动态文本较多，缓存只做有界保留，满了整体丢弃即可。
    if (m_impl->measureCache.size() >= Impl::kMeasureCacheLimit)
    {
        m_impl->measureCache.clear();
    }
    m_impl->measureCache.emplace(std::move(key), width);
    return width;
}

bool FontRasterizer::ShapeText(std::wstring_view text, uint32_t fontId, const TextStyle& style,
                               std::vector<uint16_t>& glyphIndices,
                               std::vector<float>& advancesPx)
{
    glyphIndices.clear();
    advancesPx.clear();

    if (fontId >= m_impl->fontsById.size())
    {
        return false;
    }
    const FontEntry* font = m_impl->fontsById[fontId];
    if (font == nullptr)
    {
        return false;
    }

    const std::vector<uint32_t> codePoints = DecodeUtf16(text);
    if (codePoints.empty())
    {
        return false;
    }

    std::vector<UINT16> indices(codePoints.size(), 0);
    HRESULT hr = font->face->GetGlyphIndices(
        codePoints.data(), static_cast<UINT32>(codePoints.size()), indices.data());
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("GetGlyphIndices failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    std::vector<DWRITE_GLYPH_METRICS> metrics(codePoints.size());
    hr = font->face->GetDesignGlyphMetrics(
        indices.data(), static_cast<UINT16>(indices.size()), metrics.data(), FALSE);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("GetDesignGlyphMetrics failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    // 步进按物理像素换算，与字形栅格化用的字号保持一致。
    const float emScale = style.size * m_impl->dpiScale / font->unitsPerEm;
    glyphIndices.assign(indices.begin(), indices.end());
    advancesPx.resize(metrics.size());
    for (size_t i = 0; i < metrics.size(); ++i)
    {
        advancesPx[i] = metrics[i].advanceWidth * emScale;
    }
    return true;
}

bool FontRasterizer::RasterizeGlyph(uint32_t fontId, uint16_t glyphIndex, float sizeDip,
                                    GlyphBitmap& out)
{
    out = GlyphBitmap{};

    if (fontId >= m_impl->fontsById.size())
    {
        return false;
    }
    const FontEntry* font = m_impl->fontsById[fontId];
    if (font == nullptr)
    {
        return false;
    }

    DWRITE_GLYPH_RUN run{};
    run.fontFace = font->face.Get();
    run.fontEmSize = sizeDip;
    run.glyphCount = 1;
    run.glyphIndices = &glyphIndex;
    run.bidiLevel = 0;
    run.isSideways = FALSE;

    Microsoft::WRL::ComPtr<IDWriteGlyphRunAnalysis> analysis;
    HRESULT hr = E_FAIL;
    if (m_impl->factory2 != nullptr)
    {
        // DWrite 1.1 的分析接口按 96 DPI 解释 DIP，直接传像素字号与像素基线。
        run.fontEmSize = sizeDip * m_impl->dpiScale;
        hr = m_impl->factory2->CreateGlyphRunAnalysis(
            &run, nullptr, DWRITE_RENDERING_MODE_NATURAL, DWRITE_MEASURING_MODE_NATURAL,
            DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE,
            0.0f, 0.0f, &analysis);
    }
    else
    {
        hr = m_impl->factory->CreateGlyphRunAnalysis(
            &run, m_impl->dpiScale, nullptr, DWRITE_RENDERING_MODE_NATURAL,
            DWRITE_MEASURING_MODE_NATURAL, 0.0f, 0.0f, &analysis);
    }
    if (FAILED(hr) || analysis == nullptr)
    {
        SLG_LOG_WARN("glyph analysis failed for glyph {} (0x{:08X})",
                     glyphIndex, static_cast<unsigned>(hr));
        return false;
    }

    // 灰度抗锯齿对应 ALIASED_1x1（每像素一字节覆盖率），3x1 是 ClearType 专用格式。
    RECT bounds{};
    hr = analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &bounds);
    if (FAILED(hr))
    {
        SLG_LOG_WARN("glyph bounds unavailable for glyph {} (0x{:08X})",
                     glyphIndex, static_cast<unsigned>(hr));
        return false;
    }

    out.left = static_cast<int>(bounds.left);
    out.top = static_cast<int>(bounds.top);
    out.width = static_cast<int>(bounds.right - bounds.left);
    out.height = static_cast<int>(bounds.bottom - bounds.top);
    if (out.width <= 0 || out.height <= 0)
    {
        // 空白字形（如空格）没有覆盖位图，但仍算解析成功，交给上层缓存。
        return true;
    }

    out.coverage.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height));
    hr = analysis->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &bounds, out.coverage.data(),
                                      static_cast<UINT32>(out.coverage.size()));
    if (FAILED(hr))
    {
        SLG_LOG_WARN("alpha texture for glyph {} failed (0x{:08X})",
                     glyphIndex, static_cast<unsigned>(hr));
        out = GlyphBitmap{};
        return false;
    }

    return true;
}

} // namespace gfx
