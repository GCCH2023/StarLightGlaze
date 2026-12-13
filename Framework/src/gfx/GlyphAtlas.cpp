#include "gfx/GlyphAtlas.h"

#include "core/Log.h"
#include "gfx/FontRasterizer.h"

#include <d3d11.h>

#include <algorithm>
#include <cmath>

namespace gfx
{
namespace
{
    constexpr int kAtlasWidth = 2048;
    constexpr int kAtlasHeight = 2048;
    constexpr int kAtlasPadding = 1;
}

GlyphAtlas::~GlyphAtlas()
{
    Shutdown();
}

bool GlyphAtlas::Initialize(ID3D11Device* device)
{
    if (device == nullptr)
    {
        return false;
    }

    if (m_context != nullptr)
    {
        m_context->Release();
        m_context = nullptr;
    }
    device->GetImmediateContext(&m_context);
    if (m_context == nullptr)
    {
        SLG_LOG_ERROR("TextRenderer: immediate context unavailable");
        return false;
    }

    if (!m_atlas.Initialize(device, kAtlasWidth, kAtlasHeight, TextureFormat::R8))
    {
        SLG_LOG_ERROR("glyph atlas creation failed");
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

void GlyphAtlas::Shutdown() noexcept
{
    m_glyphs.clear();
    m_atlas.Shutdown();
    m_atlasWidth = 0;
    m_atlasHeight = 0;
    m_atlasX = 0;
    m_atlasY = 0;
    m_atlasRowHeight = 0;
    if (m_context != nullptr)
    {
        m_context->Release();
        m_context = nullptr;
    }
}

uint32_t GlyphAtlas::SizeKey(float pixels)
{
    const long value = std::lround(static_cast<double>(pixels) * 64.0);
    return static_cast<uint32_t>(std::max<long>(value, 1));
}

const GlyphEntry* GlyphAtlas::Find(uint32_t fontId, uint16_t glyphIndex, uint32_t sizeKey) const
{
    const uint64_t key = (static_cast<uint64_t>(fontId) << 48) |
                         (static_cast<uint64_t>(glyphIndex) << 32) |
                         static_cast<uint64_t>(sizeKey);
    const auto found = m_glyphs.find(key);
    if (found == m_glyphs.end())
    {
        return nullptr;
    }
    return &found->second;
}

const GlyphEntry* GlyphAtlas::Add(uint32_t fontId, uint16_t glyphIndex, uint32_t sizeKey,
                                  const GlyphBitmap& bitmap)
{
    const uint64_t key = (static_cast<uint64_t>(fontId) << 48) |
                         (static_cast<uint64_t>(glyphIndex) << 32) |
                         static_cast<uint64_t>(sizeKey);

    GlyphEntry entry;
    entry.left = bitmap.left;
    entry.top = bitmap.top;
    entry.width = bitmap.width;
    entry.height = bitmap.height;

    // 空白字形没有覆盖位图，直接记一条零尺寸条目，下次命中就不再问光栅化层。
    if (entry.width <= 0 || entry.height <= 0)
    {
        const auto inserted = m_glyphs.emplace(key, entry);
        return &inserted.first->second;
    }

    int atlasX = 0;
    int atlasY = 0;
    if (!Reserve(entry.width, entry.height, atlasX, atlasY))
    {
        if (!m_atlasFullReported)
        {
            m_atlasFullReported = true;
            SLG_LOG_WARN("glyph atlas is full; further glyphs are skipped");
        }
        return nullptr;
    }

    m_atlas.UpdateOffset(
        m_context, bitmap.coverage.data(), static_cast<uint32_t>(entry.width),
        { static_cast<float>(atlasX), static_cast<float>(atlasY),
          static_cast<float>(atlasX + entry.width), static_cast<float>(atlasY + entry.height) },
        0, 0);

    const float atlasWidthF = static_cast<float>(m_atlasWidth);
    const float atlasHeightF = static_cast<float>(m_atlasHeight);
    entry.u0 = static_cast<float>(atlasX) / atlasWidthF;
    entry.v0 = static_cast<float>(atlasY) / atlasHeightF;
    entry.u1 = static_cast<float>(atlasX + entry.width) / atlasWidthF;
    entry.v1 = static_cast<float>(atlasY + entry.height) / atlasHeightF;

    const auto inserted = m_glyphs.emplace(key, entry);
    return &inserted.first->second;
}

bool GlyphAtlas::Reserve(int width, int height, int& outX, int& outY)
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

} // namespace gfx
