#pragma once

#include "gfx/ITextRenderer.h"
#include "gfx/Texture2D.h"
#include "gfx/Types.h"

#include <Windows.h>
#include <d3d11.h>
#include <dwrite_2.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

namespace gfx
{

class IRenderer;

// DirectWrite 实现的字形图集：按需把字形光栅化进 R8 图集，绘制时输出纹理四边形。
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
    float DpiScale() const override { return m_dpiScale; }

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

    struct GlyphEntry
    {
        float u0 = 0.0f;
        float v0 = 0.0f;
        float u1 = 0.0f;
        float v1 = 0.0f;
        int left = 0;
        int top = 0;
        int width = 0;
        int height = 0;
    };

    bool CreateAtlas();
    FontEntry* GetFont(const TextStyle& style, uint32_t& fontId);
    const GlyphEntry* GetGlyph(uint32_t fontId, IDWriteFontFace* face, uint16_t glyphIndex,
                               float emSize);
    bool ReserveAtlasSpace(int width, int height, int& outX, int& outY);
    float BaselineForVerticalCenter(const Rect& bounds, const TextStyle& style);

    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_factory;
    Microsoft::WRL::ComPtr<IDWriteFactory2> m_factory2;
    Microsoft::WRL::ComPtr<IDWriteFontCollection> m_fontCollection;
    Texture2D m_atlas;

    std::unordered_map<FontKey, std::unique_ptr<FontEntry>, FontKeyHash> m_fonts;
    std::unordered_map<uint64_t, GlyphEntry> m_glyphs;
    // 文本测量缓存：控件每帧都会量同一批字符串，命中后跳过字形解析与两次临时分配。
    std::unordered_map<MeasureKey, float, MeasureKeyHash> m_measureCache;
    static constexpr size_t kMeasureCacheLimit = 4096;

    int m_atlasWidth = 0;
    int m_atlasHeight = 0;
    int m_atlasX = 0;
    int m_atlasY = 0;
    int m_atlasRowHeight = 0;
    float m_dpiScale = 1.0f;
    bool m_atlasFullReported = false;
};

} // namespace gfx
