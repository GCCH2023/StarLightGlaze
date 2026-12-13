#pragma once

#include "gfx/Texture2D.h"

#include <cstdint>
#include <unordered_map>

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace gfx
{

struct GlyphBitmap;

// 图集中的一个字形：UV 与像素尺寸，宽高为 0 表示空白字形。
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

// R8 字形图集：按行推进打包字形覆盖位图，负责上传与 UV 换算。
// 只依赖 Texture2D 与设备/上下文指针，不关心字形是怎么光栅化出来的。
class GlyphAtlas final
{
public:
    GlyphAtlas() = default;
    ~GlyphAtlas();

    GlyphAtlas(const GlyphAtlas&) = delete;
    GlyphAtlas& operator=(const GlyphAtlas&) = delete;

    bool Initialize(ID3D11Device* device);
    void Shutdown() noexcept;

    const GlyphEntry* Find(uint32_t fontId, uint16_t glyphIndex, uint32_t sizeKey) const;
    // 未命中时调用：预留空间、上传位图、插入条目；图集满时只告警一次并返回 nullptr。
    const GlyphEntry* Add(uint32_t fontId, uint16_t glyphIndex, uint32_t sizeKey,
                          const GlyphBitmap& bitmap);

    TextureHandle Handle() const noexcept { return &m_atlas; }
    bool IsReady() const noexcept { return m_atlas.IsReady(); }

    // 字形按物理像素量化成 key：*64 四舍五入，最小 1。
    static uint32_t SizeKey(float pixels);

private:
    bool Reserve(int width, int height, int& outX, int& outY);

    Texture2D m_atlas;
    ID3D11DeviceContext* m_context = nullptr;
    std::unordered_map<uint64_t, GlyphEntry> m_glyphs;

    int m_atlasWidth = 0;
    int m_atlasHeight = 0;
    int m_atlasX = 0;
    int m_atlasY = 0;
    int m_atlasRowHeight = 0;
    bool m_atlasFullReported = false;
};

} // namespace gfx
