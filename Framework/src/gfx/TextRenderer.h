#pragma once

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

class UiRenderer;

struct TextStyle
{
    std::wstring family = L"Microsoft YaHei UI";
    float size = 13.0f; // DIP
    int weight = 400;   // DWRITE_FONT_WEIGHT
    Color color = { 1.0f, 1.0f, 1.0f, 1.0f };
};

// DirectWrite 字形图集：按需把字形光栅化进 R8 图集，绘制时输出纹理四边形。
class TextRenderer final
{
public:
    TextRenderer() = default;
    TextRenderer(const TextRenderer&) = delete;
    TextRenderer& operator=(const TextRenderer&) = delete;

    bool Initialize(ID3D11Device* device, float dpiScale);
    void Shutdown() noexcept;

    void SetDpiScale(float scale) noexcept;
    float DpiScale() const noexcept { return m_dpiScale; }

    float Ascent(const TextStyle& style);
    float Descent(const TextStyle& style);
    float LineHeight(const TextStyle& style);
    float MeasureWidth(std::wstring_view text, const TextStyle& style);
    // 返回能放进 maxWidth 的一行文本；放不下时截尾并追加省略号。
    std::wstring FitText(std::wstring_view text, float maxWidth, const TextStyle& style);

    // 以 (x, baselineY) 为基线原点绘制一行文本，返回文本结束处的 x。
    float DrawText(UiRenderer& renderer, float x, float baselineY, std::wstring_view text,
                   const TextStyle& style);
    void DrawTextLeft(UiRenderer& renderer, const Rect& bounds, float paddingLeft,
                      std::wstring_view text, const TextStyle& style);
    // 只在 bounds 内绘制一行左对齐文本，超出部分由 FitText 收成省略号。
    void DrawTextClipped(UiRenderer& renderer, const Rect& bounds, float paddingLeft,
                         std::wstring_view text, const TextStyle& style);
    void DrawTextRight(UiRenderer& renderer, const Rect& bounds, float paddingRight,
                       std::wstring_view text, const TextStyle& style);
    void DrawTextCentered(UiRenderer& renderer, const Rect& bounds, std::wstring_view text,
                          const TextStyle& style);

    bool IsReady() const noexcept { return m_atlasView != nullptr; }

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
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_atlas;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_atlasView;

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
