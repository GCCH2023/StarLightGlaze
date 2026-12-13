#pragma once

#include "gfx/ITextRenderer.h"

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace gfx
{

// 单个字形的 CPU 覆盖位图：每像素一字节，left/top 是相对字形原点（基线左侧）的偏移。
struct GlyphBitmap
{
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> coverage;
};

// DirectWrite 光栅化层：字体解析、度量、字形索引与覆盖率位图。
// 只碰 DirectWrite，不持有设备也不上传纹理；纹理侧由 GlyphAtlas 负责。
class FontRasterizer final
{
public:
    FontRasterizer();
    ~FontRasterizer();

    FontRasterizer(const FontRasterizer&) = delete;
    FontRasterizer& operator=(const FontRasterizer&) = delete;

    bool Initialize(float dpiScale);
    void Shutdown() noexcept;

    void SetDpiScale(float scale);
    float DpiScale() const noexcept;

    float Ascent(const TextStyle& style);
    float Descent(const TextStyle& style);
    float LineHeight(const TextStyle& style);
    // 整行宽度，单位为物理像素；结果进有界缓存。
    float MeasureWidth(std::wstring_view text, const TextStyle& style);

    // 取（必要时加载）style 对应的字体；fontId 用于字形索引与图集 key。
    bool FontFor(const TextStyle& style, uint32_t& fontId);
    // 解析码点并取字形索引与像素步进；成功时两个输出等长。
    bool ShapeText(std::wstring_view text, uint32_t fontId, const TextStyle& style,
                   std::vector<uint16_t>& glyphIndices, std::vector<float>& advancesPx);
    // 光栅化单个字形；宽高为 0 时返回 true 且位图为空（空白字形也要进上层缓存）。
    bool RasterizeGlyph(uint32_t fontId, uint16_t glyphIndex, float sizeDip, GlyphBitmap& out);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace gfx
