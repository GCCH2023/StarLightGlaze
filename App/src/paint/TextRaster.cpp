#include "paint/TextRaster.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace paint
{
namespace
{
    using Microsoft::WRL::ComPtr;

    gfx::Rect Union(const gfx::Rect& a, const gfx::Rect& b)
    {
        if (a.IsEmpty())
        {
            return b;
        }
        if (b.IsEmpty())
        {
            return a;
        }
        return { std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right),
                 std::max(a.bottom, b.bottom) };
    }

    gfx::Rect Inflate(const gfx::Rect& rect, float amount)
    {
        return { rect.left - amount, rect.top - amount, rect.right + amount,
                 rect.bottom + amount };
    }

    // 把文档坐标矩形夹取到图层并取整；返回像素坐标的闭开区间。
    bool ClipToLayer(const gfx::Rect& rect, int width, int height, int& left, int& top,
                     int& right, int& bottom)
    {
        left = std::clamp(static_cast<int>(std::floor(rect.left)), 0, width);
        top = std::clamp(static_cast<int>(std::floor(rect.top)), 0, height);
        right = std::clamp(static_cast<int>(std::ceil(rect.right)), 0, width);
        bottom = std::clamp(static_cast<int>(std::ceil(rect.bottom)), 0, height);
        return right > left && bottom > top;
    }

    std::vector<uint32_t> DecodeUtf16(std::wstring_view text, size_t begin, size_t end)
    {
        std::vector<uint32_t> codePoints;
        codePoints.reserve(end - begin);
        for (size_t i = begin; i < end; ++i)
        {
            const uint32_t unit = static_cast<uint32_t>(text[i]);
            if (unit == L'\r')
            {
                continue;
            }
            if (unit >= 0xD800u && unit <= 0xDBFFu && i + 1 < end)
            {
                const uint32_t low = static_cast<uint32_t>(text[i + 1]);
                if (low >= 0xDC00u && low <= 0xDFFFu)
                {
                    codePoints.push_back(0x10000u + ((unit - 0xD800u) << 10) + (low - 0xDC00u));
                    ++i;
                    continue;
                }
            }
            codePoints.push_back(unit);
        }
        return codePoints;
    }
} // namespace

bool TextRasterizer::Initialize()
{
    if (m_factory != nullptr && m_collection != nullptr)
    {
        return true;
    }

    HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                     reinterpret_cast<IUnknown**>(m_factory.GetAddressOf()));
    if (FAILED(hr) || m_factory == nullptr)
    {
        return false;
    }

    hr = m_factory->GetSystemFontCollection(m_collection.GetAddressOf(), FALSE);
    if (FAILED(hr) || m_collection == nullptr)
    {
        m_factory.Reset();
        return false;
    }

    if (FAILED(m_factory.As(&m_factory2)))
    {
        m_factory2.Reset();
    }
    return true;
}

void TextRasterizer::Shutdown() noexcept
{
    m_fonts.clear();
    m_collection.Reset();
    m_factory2.Reset();
    m_factory.Reset();
}

TextRasterizer::FontEntry* TextRasterizer::GetFont(const TextLayerSettings& settings) const
{
    const FontKey key{ settings.family, settings.weight, settings.italic };
    const auto found = m_fonts.find(key);
    if (found != m_fonts.end())
    {
        return found->second.get();
    }
    if (m_collection == nullptr)
    {
        return nullptr;
    }

    const auto buildEntry = [&](UINT32 familyIndex) -> std::unique_ptr<FontEntry> {
        ComPtr<IDWriteFontFamily> family;
        if (FAILED(m_collection->GetFontFamily(familyIndex, family.GetAddressOf())) ||
            family == nullptr)
        {
            return nullptr;
        }
        ComPtr<IDWriteFont> font;
        const auto weight = static_cast<DWRITE_FONT_WEIGHT>(std::clamp(settings.weight, 1, 999));
        const auto style = settings.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
        if (FAILED(family->GetFirstMatchingFont(weight, DWRITE_FONT_STRETCH_NORMAL, style,
                                                font.GetAddressOf())) ||
            font == nullptr)
        {
            return nullptr;
        }
        auto entry = std::make_unique<FontEntry>();
        if (FAILED(font->CreateFontFace(entry->face.GetAddressOf())) || entry->face == nullptr)
        {
            return nullptr;
        }
        entry->face->GetMetrics(&entry->metrics);
        if (entry->metrics.designUnitsPerEm == 0)
        {
            return nullptr;
        }
        entry->unitsPerEm = static_cast<float>(entry->metrics.designUnitsPerEm);
        return entry;
    };

    UINT32 familyIndex = 0;
    BOOL exists = FALSE;
    std::unique_ptr<FontEntry> entry;
    if (m_collection->FindFamilyName(settings.family.c_str(), &familyIndex, &exists) == S_OK &&
        exists != FALSE)
    {
        entry = buildEntry(familyIndex);
    }
    if (entry == nullptr)
    {
        // 找不到指定字体时依次退到系统中常见的中英文字体，最后用集合里的第一个。
        for (const wchar_t* fallback : { L"Microsoft YaHei UI", L"Microsoft YaHei", L"Segoe UI" })
        {
            if (m_collection->FindFamilyName(fallback, &familyIndex, &exists) == S_OK &&
                exists != FALSE)
            {
                entry = buildEntry(familyIndex);
                if (entry != nullptr)
                {
                    break;
                }
            }
        }
    }
    if (entry == nullptr && m_collection->GetFontFamilyCount() > 0)
    {
        entry = buildEntry(0);
    }
    if (entry == nullptr)
    {
        return nullptr;
    }

    FontEntry* result = entry.get();
    m_fonts.emplace(key, std::move(entry));
    return result;
}

bool TextRasterizer::BuildLayout(const TextLayerSettings& settings, int documentWidth,
                                 int documentHeight, Layout& out) const
{
    out = {};
    if (m_factory == nullptr || m_collection == nullptr || settings.size <= 0.0f ||
        documentWidth <= 0 || documentHeight <= 0)
    {
        return false;
    }

    FontEntry* font = GetFont(settings);
    if (font == nullptr)
    {
        return false;
    }

    const float size = std::max(settings.size, 1.0f);
    out.emScale = size / font->unitsPerEm;
    out.ascent = static_cast<float>(font->metrics.ascent) * out.emScale;
    out.lineHeight =
        static_cast<float>(font->metrics.ascent + font->metrics.descent +
                           font->metrics.lineGap) *
        out.emScale;
    if (out.lineHeight <= 0.0f)
    {
        out.lineHeight = size * 1.2f;
    }

    const float remainingWidth = static_cast<float>(documentWidth) - settings.originX;
    out.columnWidth = settings.wrapWidth > 1.0f ? settings.wrapWidth : remainingWidth;
    if (out.columnWidth <= 1.0f)
    {
        out.columnWidth = 1.0f;
    }

    if (settings.content.empty())
    {
        return true;
    }

    const size_t length = settings.content.size();
    size_t paragraphStart = 0;
    while (paragraphStart <= length)
    {
        size_t paragraphEnd = settings.content.find(L'\n', paragraphStart);
        const bool hasNewline = paragraphEnd != std::wstring::npos;
        if (!hasNewline)
        {
            paragraphEnd = length;
        }

        const std::vector<uint32_t> codePoints =
            DecodeUtf16(settings.content, paragraphStart, paragraphEnd);
        std::vector<UINT16> glyphIndices(codePoints.size(), 0);
        std::vector<DWRITE_GLYPH_METRICS> glyphMetrics(codePoints.size());
        if (!codePoints.empty())
        {
            if (FAILED(font->face->GetGlyphIndices(codePoints.data(),
                                                   static_cast<UINT32>(codePoints.size()),
                                                   glyphIndices.data())))
            {
                return false;
            }
            if (FAILED(font->face->GetDesignGlyphMetrics(
                    glyphIndices.data(), static_cast<UINT16>(glyphIndices.size()),
                    glyphMetrics.data(), FALSE)))
            {
                return false;
            }
        }

        Line line;
        for (size_t i = 0; i < codePoints.size(); ++i)
        {
            const float advance = static_cast<float>(glyphMetrics[i].advanceWidth) * out.emScale;
            const bool isSpace = codePoints[i] == U' ' || codePoints[i] == U'\t';
            if (line.width + advance > out.columnWidth && !line.glyphs.empty())
            {
                out.lines.push_back(std::move(line));
                line = Line{};
                // 折行点上的空格不再带走，避免新行开头多出一段空白。
                if (isSpace)
                {
                    continue;
                }
            }
            line.width += advance;
            line.glyphs.push_back(Glyph{ glyphIndices[i], advance });
        }
        out.lines.push_back(std::move(line));

        if (!hasNewline)
        {
            break;
        }
        paragraphStart = paragraphEnd + 1;
    }
    return true;
}

float TextRasterizer::LineOffset(const Layout& layout, const TextLayerSettings& settings,
                                 float lineWidth) const
{
    if (settings.align == 1)
    {
        return std::max(0.0f, (layout.columnWidth - lineWidth) * 0.5f);
    }
    if (settings.align == 2)
    {
        return std::max(0.0f, layout.columnWidth - lineWidth);
    }
    return 0.0f;
}

gfx::Rect TextRasterizer::Bounds(const TextLayerSettings& settings, int documentWidth,
                                 int documentHeight) const
{
    Layout layout;
    if (!BuildLayout(settings, documentWidth, documentHeight, layout) || layout.lines.empty())
    {
        return {};
    }

    float left = 0.0f;
    float right = 0.0f;
    bool any = false;
    for (const Line& line : layout.lines)
    {
        if (line.glyphs.empty())
        {
            continue;
        }
        const float offset = LineOffset(layout, settings, line.width);
        left = any ? std::min(left, offset) : offset;
        right = any ? std::max(right, offset + line.width) : offset + line.width;
        any = true;
    }
    if (!any)
    {
        return {};
    }

    // 字形轮廓会越过步进宽度（斜体、连笔外伸），留出一点余量再用于清除。
    const float pad = std::max(2.0f, settings.size * 0.25f);
    const gfx::Rect text{ settings.originX + left, settings.originY,
                          settings.originX + right,
                          settings.originY +
                              static_cast<float>(layout.lines.size()) * layout.lineHeight };
    return Inflate(text, pad);
}

gfx::Rect TextRasterizer::Rasterize(const TextLayerSettings& settings, int documentWidth,
                                    int documentHeight, BitmapLayer& target,
                                    const gfx::Rect& clearBounds)
{
    const int width = target.Width();
    const int height = target.Height();
    if (width <= 0 || height <= 0)
    {
        return {};
    }

    int clearLeft = 0;
    int clearTop = 0;
    int clearRight = 0;
    int clearBottom = 0;
    const bool hasClear =
        ClipToLayer(clearBounds, width, height, clearLeft, clearTop, clearRight, clearBottom);

    uint8_t* pixels = target.WritablePixels();
    const size_t pitch = target.RowPitch();
    gfx::Rect dirty{};
    if (hasClear)
    {
        for (int y = clearTop; y < clearBottom; ++y)
        {
            std::memset(pixels + static_cast<size_t>(y) * pitch +
                            static_cast<size_t>(clearLeft) * 4,
                        0, static_cast<size_t>(clearRight - clearLeft) * 4);
        }
        dirty = { static_cast<float>(clearLeft), static_cast<float>(clearTop),
                  static_cast<float>(clearRight), static_cast<float>(clearBottom) };
    }

    Layout layout;
    if (!BuildLayout(settings, documentWidth, documentHeight, layout) || layout.lines.empty())
    {
        if (hasClear)
        {
            target.MarkDirtyArea(clearLeft, clearTop, clearRight, clearBottom);
        }
        return {};
    }

    FontEntry* font = GetFont(settings);
    if (font == nullptr)
    {
        return {};
    }

    const float source[3] = { std::clamp(settings.color.r, 0.0f, 1.0f),
                              std::clamp(settings.color.g, 0.0f, 1.0f),
                              std::clamp(settings.color.b, 0.0f, 1.0f) };
    const float sourceAlpha = std::clamp(settings.color.a, 0.0f, 1.0f);
    gfx::Rect coverage{};

    for (size_t lineIndex = 0; lineIndex < layout.lines.size(); ++lineIndex)
    {
        const Line& line = layout.lines[lineIndex];
        if (line.glyphs.empty())
        {
            continue;
        }

        std::vector<UINT16> indices(line.glyphs.size());
        std::vector<FLOAT> advances(line.glyphs.size());
        for (size_t i = 0; i < line.glyphs.size(); ++i)
        {
            indices[i] = line.glyphs[i].index;
            advances[i] = line.glyphs[i].advance;
        }

        const float baselineX =
            std::round(settings.originX + LineOffset(layout, settings, line.width));
        const float baselineY =
            std::round(settings.originY + static_cast<float>(lineIndex) * layout.lineHeight +
                       layout.ascent);

        DWRITE_GLYPH_RUN run{};
        run.fontFace = font->face.Get();
        run.fontEmSize = settings.size;
        run.glyphCount = static_cast<UINT32>(line.glyphs.size());
        run.glyphIndices = indices.data();
        run.glyphAdvances = advances.data();
        run.isSideways = FALSE;
        run.bidiLevel = 0;

        ComPtr<IDWriteGlyphRunAnalysis> analysis;
        // 新版接口按 DIP 解释字号，这里一格 DIP 就是一格画布像素；
        // 基础接口用 pixelsPerDip 做同样的换算。
        // 分析原点固定为 (0,0)：GetAlphaTextureBounds 给出的矩形已经带上传入的基线原点，
        // 这里再传一次会在填写像素时把坐标叠加两遍（字形整体偏到两倍远）。
        HRESULT runHr = E_FAIL;
        if (m_factory2 != nullptr)
        {
            runHr = m_factory2->CreateGlyphRunAnalysis(
                &run, nullptr, DWRITE_RENDERING_MODE_NATURAL, DWRITE_MEASURING_MODE_NATURAL,
                DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, 0.0f, 0.0f,
                analysis.GetAddressOf());
        }
        else
        {
            runHr = m_factory->CreateGlyphRunAnalysis(
                &run, 1.0f, nullptr, DWRITE_RENDERING_MODE_NATURAL,
                DWRITE_MEASURING_MODE_NATURAL, 0.0f, 0.0f, analysis.GetAddressOf());
        }
        if (FAILED(runHr) || analysis == nullptr)
        {
            continue;
        }

        RECT textureBounds{};
        const HRESULT boundsHr =
            analysis->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &textureBounds);
        if (FAILED(boundsHr))
        {
            continue;
        }
        const int runWidth = static_cast<int>(textureBounds.right - textureBounds.left);
        const int runHeight = static_cast<int>(textureBounds.bottom - textureBounds.top);
        if (runWidth <= 0 || runHeight <= 0)
        {
            continue;
        }

        std::vector<uint8_t> alpha(static_cast<size_t>(runWidth) * runHeight);
        const HRESULT textureHr =
            analysis->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &textureBounds, alpha.data(),
                                         static_cast<UINT32>(alpha.size()));
        if (FAILED(textureHr))
        {
            continue;
        }

        const int runLeft = static_cast<int>(baselineX) + static_cast<int>(textureBounds.left);
        const int runTop = static_cast<int>(baselineY) + static_cast<int>(textureBounds.top);
        for (int y = 0; y < runHeight; ++y)
        {
            const int py = runTop + y;
            if (py < 0 || py >= height)
            {
                continue;
            }
            const uint8_t* sourceRow = alpha.data() + static_cast<size_t>(y) * runWidth;
            uint8_t* destRow = pixels + static_cast<size_t>(py) * pitch;
            for (int x = 0; x < runWidth; ++x)
            {
                const uint8_t coverage8 = sourceRow[x];
                if (coverage8 == 0)
                {
                    continue;
                }
                const int px = runLeft + x;
                if (px < 0 || px >= width)
                {
                    continue;
                }
                const float a = sourceAlpha * (static_cast<float>(coverage8) / 255.0f);
                if (a <= 0.0f)
                {
                    continue;
                }
                uint8_t* pixel = destRow + static_cast<size_t>(px) * 4;
                const float destinationAlpha = static_cast<float>(pixel[3]) / 255.0f;
                const float outAlpha = a + destinationAlpha * (1.0f - a);
                if (outAlpha <= 0.0001f)
                {
                    continue;
                }
                for (int channel = 0; channel < 3; ++channel)
                {
                    const float destination = static_cast<float>(pixel[channel]) / 255.0f;
                    const float blended =
                        (source[channel] * a + destination * destinationAlpha * (1.0f - a)) /
                        outAlpha;
                    pixel[channel] = static_cast<uint8_t>(
                        std::lround(std::clamp(blended, 0.0f, 1.0f) * 255.0f));
                }
                pixel[3] = static_cast<uint8_t>(std::lround(outAlpha * 255.0f));
            }
        }

        const gfx::Rect runRect{ static_cast<float>(runLeft), static_cast<float>(runTop),
                                 static_cast<float>(runLeft + runWidth),
                                 static_cast<float>(runTop + runHeight) };
        coverage = Union(coverage, runRect);
    }

    // 新旧覆盖范围一起标脏：旧文字已清掉，新文字刚写入，纹理需要整块重传。
    const gfx::Rect marked = Union(dirty, Inflate(coverage, 1.0f));
    int markLeft = 0;
    int markTop = 0;
    int markRight = 0;
    int markBottom = 0;
    if (ClipToLayer(marked, width, height, markLeft, markTop, markRight, markBottom))
    {
        target.MarkDirtyArea(markLeft, markTop, markRight, markBottom);
    }

    int clipLeft = 0;
    int clipTop = 0;
    int clipRight = 0;
    int clipBottom = 0;
    if (ClipToLayer(coverage, width, height, clipLeft, clipTop, clipRight, clipBottom))
    {
        return { static_cast<float>(clipLeft), static_cast<float>(clipTop),
                 static_cast<float>(clipRight), static_cast<float>(clipBottom) };
    }
    return {};
}

} // namespace paint
