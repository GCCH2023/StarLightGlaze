#pragma once

#include "gfx/Types.h"
#include "paint/BitmapLayer.h"

#include <Windows.h>
#include <dwrite.h>
#include <dwrite_2.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace paint
{

// 文字图层的排版参数：坐标与字号都以画布像素为单位。
struct TextLayerSettings
{
    std::wstring content;
    std::wstring family = L"Microsoft YaHei UI";
    float size = 48.0f;
    // DWRITE_FONT_WEIGHT；400 常规、700 粗体。
    int weight = 400;
    bool italic = false;
    // 0 左、1 居中、2 右，相对换行列宽排版。
    int align = 0;
    gfx::Color color{ 0.09f, 0.10f, 0.12f, 1.0f };
    // 文本块左上角在画布上的位置。
    float originX = 0.0f;
    float originY = 0.0f;
    // 换行列宽；<=0 表示从 originX 到画布右边的剩余宽度。
    float wrapWidth = 0.0f;
};

// 把文字光栅化进 CPU 位图图层。DirectWrite 负责字形轮廓与灰度抗锯齿，
// 输出沿用图层现有的直通 alpha 存储，与笔刷内容共用同一条合成路径。
class TextRasterizer final
{
public:
    TextRasterizer() = default;
    TextRasterizer(const TextRasterizer&) = delete;
    TextRasterizer& operator=(const TextRasterizer&) = delete;

    bool Initialize();
    void Shutdown() noexcept;
    bool IsReady() const noexcept { return m_factory != nullptr; }

    // 文本块的排版范围（文档像素）；空文本返回空矩形。
    gfx::Rect Bounds(const TextLayerSettings& settings, int documentWidth,
                     int documentHeight) const;

    // 先清掉 clearBounds 再重绘整段文字，并把新旧覆盖范围标记为脏。
    // 返回本次绘制的覆盖范围；空文本返回空矩形。
    gfx::Rect Rasterize(const TextLayerSettings& settings, int documentWidth,
                        int documentHeight, BitmapLayer& target,
                        const gfx::Rect& clearBounds = {});

private:
    struct FontKey
    {
        std::wstring family;
        int weight = 400;
        bool italic = false;

        bool operator==(const FontKey& other) const noexcept
        {
            return weight == other.weight && italic == other.italic && family == other.family;
        }
    };

    struct FontKeyHash
    {
        size_t operator()(const FontKey& key) const noexcept
        {
            return std::hash<std::wstring>{}(key.family) ^
                   (static_cast<size_t>(key.weight) * 31u) ^ (key.italic ? 7u : 0u);
        }
    };

    struct FontEntry
    {
        Microsoft::WRL::ComPtr<IDWriteFontFace> face;
        DWRITE_FONT_METRICS metrics{};
        float unitsPerEm = 0.0f;
    };

    struct Glyph
    {
        UINT16 index = 0;
        float advance = 0.0f;
    };

    struct Line
    {
        std::vector<Glyph> glyphs;
        float width = 0.0f;
    };

    struct Layout
    {
        std::vector<Line> lines;
        float emScale = 0.0f;
        float lineHeight = 0.0f;
        float ascent = 0.0f;
        float columnWidth = 0.0f;
    };

    FontEntry* GetFont(const TextLayerSettings& settings) const;
    bool BuildLayout(const TextLayerSettings& settings, int documentWidth, int documentHeight,
                     Layout& out) const;
    float LineOffset(const Layout& layout, const TextLayerSettings& settings, float lineWidth) const;

    Microsoft::WRL::ComPtr<IDWriteFactory> m_factory;
    // 新版分析接口在部分驱动上才能给出灰度纹理，缺失时退回基础接口。
    Microsoft::WRL::ComPtr<IDWriteFactory2> m_factory2;
    Microsoft::WRL::ComPtr<IDWriteFontCollection> m_collection;
    // 字体缓存只在首次查询时填充，Bounds 保持 const。
    mutable std::unordered_map<FontKey, std::unique_ptr<FontEntry>, FontKeyHash> m_fonts;
};

} // namespace paint
