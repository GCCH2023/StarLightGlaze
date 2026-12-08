#include "paint/BitmapLayer.h"

#include "paint/SelectionMask.h"

#include "core/Log.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <new>

namespace paint
{
namespace
{
    float SmoothStep(float edge0, float edge1, float value)
    {
        if (edge1 <= edge0)
        {
            return value >= edge1 ? 1.0f : 0.0f;
        }
        const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // 单段落点预算：一帧里铺多少个落点是安全的。
    //
    // 步数按 length / spacing 线性增长，快速甩笔叠上小间距（面板最小 1%）时，
    // 一段就能算出上千个落点；落点又是一次 (2r)² 的逐像素循环，于是出现
    // "细笔尖点数爆炸" 与 "大笔刷面积爆炸" 两种极端。两道闸各自挡住一边：
    // 点数上限兜住极细笔尖的长度，面积预算（约等于一次百万元素的重绘）
    // 兜住大笔刷的小间距——两者都是按一帧的量级定的，不是按手感定的。
    // 超预算时不丢覆盖：步距整体放稀，落点仍均匀铺满整段，只是密度低于设定。
    constexpr int kMaxDabsPerSegment = 512;
    constexpr long long kMaxDabPixelsPerSegment = 1LL * 1024 * 1024;

    // 限流只在第一次触发时记一条日志：极端参数下每段都会命中，刷屏没有新信息。
    std::atomic<bool> g_dabBudgetWarned{ false };
}

bool BitmapLayer::Reset(int width, int height)
{
    if (width <= 0 || height <= 0)
    {
        return false;
    }

    // 先在局部缓冲里分配，成功后再交换：内存不足时原有尺寸与像素完全不受影响。
    std::vector<uint8_t> pixels;
    try
    {
        pixels.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4, 0);
    }
    catch (const std::bad_alloc&)
    {
        return false;
    }
    m_pixels.swap(pixels);
    m_width = width;
    m_height = height;
    m_originX = 0;
    m_originY = 0;
    m_hasDirty = false;
    m_hasThumbnailDirty = false;
    ++m_revision;
    return true;
}

void BitmapLayer::Clear()
{
    std::fill(m_pixels.begin(), m_pixels.end(), uint8_t{ 0 });
    MarkDirty(0, 0, m_width, m_height);
}

void BitmapLayer::ClearArea(int left, int top, int right, int bottom)
{
    const int clampedLeft = std::clamp(left, 0, m_width);
    const int clampedTop = std::clamp(top, 0, m_height);
    const int clampedRight = std::clamp(right, 0, m_width);
    const int clampedBottom = std::clamp(bottom, 0, m_height);
    if (clampedRight <= clampedLeft || clampedBottom <= clampedTop || m_pixels.empty())
    {
        return;
    }
    const size_t rowBytes = static_cast<size_t>(clampedRight - clampedLeft) * 4;
    for (int y = clampedTop; y < clampedBottom; ++y)
    {
        uint8_t* row =
            m_pixels.data() + (static_cast<size_t>(y) * static_cast<size_t>(m_width) +
                               static_cast<size_t>(clampedLeft)) * 4;
        std::memset(row, 0, rowBytes);
    }
    MarkDirty(clampedLeft, clampedTop, clampedRight, clampedBottom);
}

void BitmapLayer::Dab(float x, float y, const Brush& brush, bool erase, float pressure,
                      const TextureMap* tip, const TextureMap* paper, PickupColor* pickup,
                      const BitmapLayer* sampleFrom, const SelectionMask* selection)
{
    if (m_width <= 0 || m_height <= 0)
    {
        return;
    }

    // 二值笔的笔尖大小固定由用户选择，不随笔压缩放：像素画要求每段落点直径一致。
    const float radius = brush.binary ? brush.radius : brush.RadiusAt(pressure);
    // 二值笔先把落点吸到像素中心：硬掩码没有抗锯齿，落点停在亚像素位置时，
    // "距离 ≤ 半径"的判定会随浮点误差在边缘抖出参差的锯齿。吸到中心后圆内像素整块
    // 填满、圆外整块留空，台阶正好落在像素边界上。
    if (brush.binary)
    {
        x = std::floor(x) + 0.5f;
        y = std::floor(y) + 0.5f;
    }
    const float inner = radius * std::clamp(brush.hardness, 0.0f, 1.0f);
    // 半径不足 1px 时按像素中心采样会漏掉落点所在像素，1px 画笔会出现断点；
    // 改为只把落点所在像素按满覆盖填充，沿笔迹连续落点即可画出连续细线。
    const bool subPixel = radius < 0.75f;
    const int centerX = static_cast<int>(std::floor(x));
    const int centerY = static_cast<int>(std::floor(y));
    // 二值笔的不透明度只认面板里的用户设置（含颜色自身 alpha），不乘笔压：
    // 硬掩码配上笔压透明会在笔画内部留下深浅不一的像素，看起来像被柔化过。
    float alpha = brush.binary
                      ? std::clamp(brush.opacity * brush.color.a, 0.0f, 1.0f)
                      : std::clamp(brush.OpacityAt(pressure) * brush.color.a, 0.0f, 1.0f);
    // 稀释按比例压低这一笔的覆盖度，底下的纸色会更多地透出来。
    // 二值笔不吃稀释：面板不给这一行，掩码也只有两档，再压覆盖度只会让它变成柔边。
    if (!brush.binary)
    {
        alpha *= 1.0f - std::clamp(brush.dilution, 0.0f, 1.0f) * 0.7f;
    }
    if (alpha <= 0.0f)
    {
        return;
    }

    // 二值笔不调制纹理：面板没有笔尖/纸纹这两行，硬掩码也没有可调的
    // 灰阶来承载纹理，强行相乘只会把"满值"打成一片噪点。
    const float tipStrength =
        (!brush.binary && tip != nullptr && !tip->Empty()) ? std::clamp(brush.tipTexture, 0.0f, 1.0f)
                                                           : 0.0f;
    const float paperStrength = (!brush.binary && paper != nullptr && !paper->Empty())
                                    ? std::clamp(brush.paperTexture, 0.0f, 1.0f)
                                    : 0.0f;
    // 笔尖局部坐标：把 [-radius, radius] 映射到纹理的 [0,1]。
    const float invTipSpan = 0.5f / radius;
    const float paperExtent = paperStrength > 0.0f ? static_cast<float>(paper->extent) : 1.0f;
    const float invPaperExtent = 1.0f / paperExtent;

    const int left = std::max(static_cast<int>(std::floor(x - radius)), 0);
    const int top = std::max(static_cast<int>(std::floor(y - radius)), 0);
    const int right = std::min(static_cast<int>(std::ceil(x + radius)), m_width);
    const int bottom = std::min(static_cast<int>(std::ceil(y + radius)), m_height);
    if (right <= left || bottom <= top)
    {
        return;
    }

    float source[3] = {
        std::clamp(brush.color.r, 0.0f, 1.0f),
        std::clamp(brush.color.g, 0.0f, 1.0f),
        std::clamp(brush.color.b, 0.0f, 1.0f),
    };

    // 混色：取色来源是落笔前的整层备份，避免把这一笔自己刚画上的颜色又取回来；
    // 色延伸决定取到的那份颜色在整笔中保留多久，1 为一直沿用起笔颜色。
    // 二值笔两种都不做：面板不列这两行，它的笔迹是单一实色。
    if (pickup != nullptr && !brush.binary)
    {
        const float mixing = std::clamp(brush.mixing, 0.0f, 1.0f);
        const float extend = std::clamp(brush.colorExtend, 0.0f, 1.0f);
        if (mixing > 0.0f || extend > 0.0f)
        {
            const BitmapLayer* canvas = sampleFrom != nullptr ? sampleFrom : this;
            const gfx::Color picked =
                canvas->PixelColorAt(static_cast<int>(x), static_cast<int>(y));
            if (!pickup->valid)
            {
                pickup->color = picked;
                pickup->valid = true;
            }
            else
            {
                const float follow = 1.0f - extend;
                pickup->color.r += (picked.r - pickup->color.r) * follow;
                pickup->color.g += (picked.g - pickup->color.g) * follow;
                pickup->color.b += (picked.b - pickup->color.b) * follow;
            }
            const float carried[3] = { pickup->color.r, pickup->color.g, pickup->color.b };
            for (int channel = 0; channel < 3; ++channel)
            {
                source[channel] += (carried[channel] - source[channel]) * mixing;
            }
        }
    }

    for (int py = top; py < bottom; ++py)
    {
        const float dy = (static_cast<float>(py) + 0.5f) - y;
        uint8_t* row = &m_pixels[(static_cast<size_t>(py) * static_cast<size_t>(m_width)) * 4];

        for (int px = left; px < right; ++px)
        {
            const float dx = (static_cast<float>(px) + 0.5f) - x;
            float coverage = 0.0f;
            if (subPixel)
            {
                if (px != centerX || py != centerY)
                {
                    continue;
                }
                coverage = 1.0f;
            }
            else
            {
                const float distance = std::sqrt(dx * dx + dy * dy);
                if (distance >= radius)
                {
                    continue;
                }
                // 二值笔：圆内一律满值（圆外上面已经跳过），中间没有过渡带。
                // 这就是"二值"的全部技术含义——边缘既无抗锯齿也无柔边。
                coverage = brush.binary ? 1.0f
                                        : 1.0f - SmoothStep(inner, radius, distance);
            }
            if (brush.binary && !erase)
            {
                // 像素画的要求：圆内像素整块落色，选区也按硬阈值取舍，
                // 不做任何覆盖度渐变——边缘因此是清晰的像素台阶而不是柔边。
                if (selection != nullptr && selection->At(px, py) < 128)
                {
                    continue;
                }
            }
            // 纹理只调制覆盖度：笔尖纹理给出笔毛疏密，纸纹给出画布颗粒，
            // 两者都按"1 为无影响"做插值，强度为 0 时结果与纯色圆点完全一致。
            float texture = 1.0f;
            if (tipStrength > 0.0f)
            {
                const float tipSample =
                    tip->Sample(0.5f + dx * invTipSpan, 0.5f + dy * invTipSpan);
                texture *= 1.0f - tipStrength * (1.0f - tipSample);
            }
            if (paperStrength > 0.0f)
            {
                const float paperSample = paper->Sample(
                    (static_cast<float>(px) + 0.5f) * invPaperExtent,
                    (static_cast<float>(py) + 0.5f) * invPaperExtent);
                texture *= 1.0f - paperStrength * (1.0f - paperSample);
            }
            float selectionMask = 1.0f;
            if (selection != nullptr)
            {
                // 二值笔按硬阈值取选区，避免选区边缘出现半透明过渡。
                selectionMask = brush.binary ? (selection->At(px, py) >= 128 ? 1.0f : 0.0f)
                                             : selection->CoverageAt(px, py);
            }
            const float a = coverage * alpha * texture * selectionMask;
            if (a <= 0.0f)
            {
                continue;
            }

            uint8_t* pixel = row + static_cast<size_t>(px) * 4;
            // 二值笔以"落笔前"的备份为底：同一条笔迹里重叠的落点反复覆盖同一像素时，
            // 结果仍等于"前景色按面板不透明度叠一次"，不会越叠越深，整条线透明度一致。
            uint8_t base[4] = { pixel[0], pixel[1], pixel[2], pixel[3] };
            if (brush.binary && sampleFrom != nullptr)
            {
                const int sampleX = px + m_originX - sampleFrom->OriginX();
                const int sampleY = py + m_originY - sampleFrom->OriginY();
                if (sampleX >= 0 && sampleY >= 0 && sampleX < sampleFrom->Width() &&
                    sampleY < sampleFrom->Height())
                {
                    const uint8_t* sample =
                        sampleFrom->Pixels() +
                        static_cast<size_t>(sampleY) * static_cast<size_t>(sampleFrom->RowPitch()) +
                        static_cast<size_t>(sampleX) * 4;
                    base[0] = sample[0];
                    base[1] = sample[1];
                    base[2] = sample[2];
                    base[3] = sample[3];
                }
            }
            const float destinationAlpha = static_cast<float>(base[3]) / 255.0f;
            if (erase)
            {
                pixel[3] = static_cast<uint8_t>(
                    std::lround(destinationAlpha * (1.0f - a) * 255.0f));
                continue;
            }

            const float outAlpha = a + destinationAlpha * (1.0f - a);
            if (outAlpha <= 0.0001f)
            {
                continue;
            }

            for (int channel = 0; channel < 3; ++channel)
            {
                const float destination = static_cast<float>(base[channel]) / 255.0f;
                const float blended =
                    (source[channel] * a + destination * destinationAlpha * (1.0f - a)) /
                    outAlpha;
                pixel[channel] = static_cast<uint8_t>(
                    std::lround(std::clamp(blended, 0.0f, 1.0f) * 255.0f));
            }
            pixel[3] = static_cast<uint8_t>(std::lround(outAlpha * 255.0f));
        }
    }

    MarkDirty(left, top, right, bottom);
}

void BitmapLayer::StrokeTo(float fromX, float fromY, float toX, float toY, const Brush& brush,
                           bool erase, float pressure, const TextureMap* tip,
                           const TextureMap* paper, PickupColor* pickup,
                           const BitmapLayer* sampleFrom, const SelectionMask* selection)
{
    if (m_width <= 0 || m_height <= 0)
    {
        return;
    }

    // 间距按低压后的实际直径取，压力很小时不会铺出一串重叠的大点；
    // 下限 0.5px 兜住极细笔尖，避免一段短线被切出成千上万个落点。
    // 二值笔的直径同样不随笔压变化，保证整条线宽度一致。
    const float radius = brush.binary ? brush.radius : brush.RadiusAt(pressure);
    const float spacing = std::max(std::clamp(brush.spacing, 0.01f, 1.0f) * radius * 2.0f, 0.5f);
    const float dx = toX - fromX;
    const float dy = toY - fromY;
    const float length = std::sqrt(dx * dx + dy * dy);
    if (length < 0.01f)
    {
        return;
    }

    const int steps = std::max(1, static_cast<int>(std::ceil(length / spacing)));
    // 每点覆盖面积按外接方形 (2r)² 估：软掩码是逐像素循环，代价基本跟面积成正比；
    // 两道闸取小，取值理由见上面的常量注释。
    const float dabExtent = radius * 2.0f;
    const long long stepsByArea =
        kMaxDabPixelsPerSegment /
        std::max(1LL, static_cast<long long>(dabExtent * dabExtent));
    const int budget = static_cast<int>(
        std::clamp(stepsByArea, 1LL, static_cast<long long>(kMaxDabsPerSegment)));
    const int effectiveSteps = std::min(steps, budget);
    if (effectiveSteps < steps && !g_dabBudgetWarned.exchange(true))
    {
        // 超预算：落点均匀撒满整段，省掉的是中间那些；覆盖不变，密度低于设定。
        // 只记一次——参数设成这样之后每一段都会命中，刷屏没有新信息。
        SLG_LOG_WARN(
            "stroke dab budget hit: {} dabs -> {} (radius {:.1f}px, spacing {:.2f}px); "
            "segments this long are drawn sparser than the spacing setting",
            steps, effectiveSteps, static_cast<double>(radius), static_cast<double>(spacing));
    }
    for (int step = 1; step <= effectiveSteps; ++step)
    {
        const float t = static_cast<float>(step) / static_cast<float>(effectiveSteps);
        Dab(fromX + dx * t, fromY + dy * t, brush, erase, pressure, tip, paper, pickup,
            sampleFrom, selection);
    }
}

gfx::Color BitmapLayer::PixelColorAt(int pixelX, int pixelY) const noexcept
{
    // 图层是透明底，取色要给出"看到"的颜色，所以按白底合成。
    // 局部缓冲（落笔备份）按原点把文档坐标换算到自己的像素坐标。
    const int localX = pixelX - m_originX;
    const int localY = pixelY - m_originY;
    if (localX < 0 || localY < 0 || localX >= m_width || localY >= m_height ||
        m_pixels.empty())
    {
        return { 1.0f, 1.0f, 1.0f, 1.0f };
    }

    const uint8_t* pixel =
        m_pixels.data() + (static_cast<size_t>(localY) * static_cast<size_t>(m_width) +
                           static_cast<size_t>(localX)) * 4;
    const float alpha = static_cast<float>(pixel[3]) / 255.0f;
    return {
        static_cast<float>(pixel[0]) / 255.0f * alpha + (1.0f - alpha),
        static_cast<float>(pixel[1]) / 255.0f * alpha + (1.0f - alpha),
        static_cast<float>(pixel[2]) / 255.0f * alpha + (1.0f - alpha),
        1.0f,
    };
}

gfx::Rect BitmapLayer::TakeDirty()
{
    if (!m_hasDirty)
    {
        return {};
    }

    m_hasDirty = false;
    return { static_cast<float>(m_dirtyLeft), static_cast<float>(m_dirtyTop),
             static_cast<float>(m_dirtyRight), static_cast<float>(m_dirtyBottom) };
}

gfx::Rect BitmapLayer::TakeThumbnailDirty()
{
    if (!m_hasThumbnailDirty)
    {
        return {};
    }

    m_hasThumbnailDirty = false;
    return { static_cast<float>(m_thumbnailDirtyLeft),
             static_cast<float>(m_thumbnailDirtyTop),
             static_cast<float>(m_thumbnailDirtyRight),
             static_cast<float>(m_thumbnailDirtyBottom) };
}

bool BitmapLayer::CopyFrom(const BitmapLayer& source)
{
    if (this == &source)
    {
        return m_width > 0 && m_height > 0;
    }
    if (source.m_width <= 0 || source.m_height <= 0)
    {
        return false;
    }
    // 内容整幅替换，交给 Reset 处理分配失败时保持原样的问题。
    if (m_width != source.m_width || m_height != source.m_height)
    {
        if (!Reset(source.m_width, source.m_height))
        {
            return false;
        }
    }
    m_pixels = source.m_pixels;
    m_originX = source.m_originX;
    m_originY = source.m_originY;
    m_hasDirty = false;
    m_hasThumbnailDirty = false;
    return true;
}

bool BitmapLayer::GrowTo(int left, int top, int right, int bottom, const BitmapLayer& source)
{
    if (right <= left || bottom <= top || source.m_pixels.empty())
    {
        return false;
    }
    if (m_width > 0 && left >= m_originX && top >= m_originY &&
        right <= m_originX + m_width && bottom <= m_originY + m_height)
    {
        return true;
    }

    // 新范围是旧范围与请求范围的并集：旧像素已经是落笔前的正确内容，新露出的
    // 部分这一笔还没碰过，直接从来源图层复制，因此不需要整层备份。
    const int newLeft = m_width > 0 ? std::min(left, m_originX) : left;
    const int newTop = m_height > 0 ? std::min(top, m_originY) : top;
    const int newRight = m_width > 0 ? std::max(right, m_originX + m_width) : right;
    const int newBottom = m_height > 0 ? std::max(bottom, m_originY + m_height) : bottom;
    const int newWidth = newRight - newLeft;
    const int newHeight = newBottom - newTop;

    std::vector<uint8_t> next;
    try
    {
        next.assign(static_cast<size_t>(newWidth) * static_cast<size_t>(newHeight) * 4, 0);
    }
    catch (const std::bad_alloc&)
    {
        return false;
    }

    // 先把旧的局部缓冲原样搬进新缓冲。
    for (int y = 0; y < m_height; ++y)
    {
        std::copy(m_pixels.data() + static_cast<size_t>(y) * static_cast<size_t>(m_width) * 4,
                  m_pixels.data() +
                      (static_cast<size_t>(y) * static_cast<size_t>(m_width) +
                       static_cast<size_t>(m_width)) *
                          4,
                  next.data() +
                      ((static_cast<size_t>(y) + static_cast<size_t>(m_originY - newTop)) *
                           static_cast<size_t>(newWidth) +
                       static_cast<size_t>(m_originX - newLeft)) *
                          4);
    }

    // 旧缓冲没覆盖的行/列从来源补齐；来源原点可能是 0，也可能是另一块局部缓冲。
    const int sourceOriginX = source.m_originX;
    const int sourceOriginY = source.m_originY;
    for (int y = 0; y < newHeight; ++y)
    {
        const int docY = newTop + y;
        const int sourceY = docY - sourceOriginY;
        if (sourceY < 0 || sourceY >= source.m_height)
        {
            continue;
        }
        uint8_t* destination =
            next.data() + static_cast<size_t>(y) * static_cast<size_t>(newWidth) * 4;
        const bool oldRow = m_height > 0 && docY >= m_originY && docY < m_originY + m_height;
        // 这一行由旧缓冲覆盖的列区间（新缓冲坐标）。
        const int oldBegin = oldRow ? m_originX - newLeft : 0;
        const int oldEnd = oldRow ? oldBegin + m_width : 0;

        const auto copySpan = [&](int begin, int end)
        {
            if (end <= begin)
            {
                return;
            }
            const int sourceX = newLeft + begin - sourceOriginX;
            const int spanPixels = end - begin;
            if (sourceX < 0 || sourceX + spanPixels > source.m_width)
            {
                return;
            }
            std::memcpy(destination + static_cast<size_t>(begin) * 4,
                        source.m_pixels.data() +
                            (static_cast<size_t>(sourceY) * static_cast<size_t>(source.m_width) +
                             static_cast<size_t>(sourceX)) *
                                4,
                        static_cast<size_t>(spanPixels) * 4);
        };
        if (!oldRow)
        {
            copySpan(0, newWidth);
        }
        else
        {
            copySpan(0, oldBegin);
            copySpan(oldEnd, newWidth);
        }
    }

    m_pixels.swap(next);
    m_width = newWidth;
    m_height = newHeight;
    m_originX = newLeft;
    m_originY = newTop;
    m_hasDirty = false;
    ++m_revision;
    return true;
}

std::vector<uint8_t> BitmapLayer::ReadArea(int left, int top, int right, int bottom) const
{
    left = std::clamp(left, 0, m_width);
    top = std::clamp(top, 0, m_height);
    right = std::clamp(right, 0, m_width);
    bottom = std::clamp(bottom, 0, m_height);
    if (right <= left || bottom <= top)
    {
        return {};
    }

    const size_t rowBytes = static_cast<size_t>(right - left) * 4;
    std::vector<uint8_t> out;
    try
    {
        out.resize(rowBytes * static_cast<size_t>(bottom - top));
    }
    catch (const std::bad_alloc&)
    {
        return {};
    }
    for (int y = top; y < bottom; ++y)
    {
        const uint8_t* row =
            m_pixels.data() + (static_cast<size_t>(y) * static_cast<size_t>(m_width) +
                               static_cast<size_t>(left)) * 4;
        std::copy(row, row + rowBytes, out.data() + static_cast<size_t>(y - top) * rowBytes);
    }
    return out;
}

void BitmapLayer::WriteArea(int left, int top, int right, int bottom, const uint8_t* data)
{
    if (data == nullptr)
    {
        return;
    }
    const int clampedLeft = std::clamp(left, 0, m_width);
    const int clampedTop = std::clamp(top, 0, m_height);
    const int clampedRight = std::clamp(right, 0, m_width);
    const int clampedBottom = std::clamp(bottom, 0, m_height);
    if (clampedRight <= clampedLeft || clampedBottom <= clampedTop)
    {
        return;
    }

    // 缓冲按原参数（未夹取前）取宽，夹取后宽度变小就要按行跳读。
    const size_t sourcePitch = static_cast<size_t>(right - left) * 4;
    const size_t rowBytes = static_cast<size_t>(clampedRight - clampedLeft) * 4;
    for (int y = clampedTop; y < clampedBottom; ++y)
    {
        const size_t sourceOffset = static_cast<size_t>(y - top) * sourcePitch +
                                    static_cast<size_t>(clampedLeft - left) * 4;
        uint8_t* row =
            m_pixels.data() + (static_cast<size_t>(y) * static_cast<size_t>(m_width) +
                               static_cast<size_t>(clampedLeft)) * 4;
        std::copy(data + sourceOffset, data + sourceOffset + rowBytes, row);
    }
    MarkDirty(clampedLeft, clampedTop, clampedRight, clampedBottom);
}

void BitmapLayer::WriteAreaFrom(int left, int top, int right, int bottom, const uint8_t* source,
                               uint32_t sourcePitch)
{
    if (source == nullptr)
    {
        return;
    }
    const int clampedLeft = std::clamp(left, 0, m_width);
    const int clampedTop = std::clamp(top, 0, m_height);
    const int clampedRight = std::clamp(right, 0, m_width);
    const int clampedBottom = std::clamp(bottom, 0, m_height);
    if (clampedRight <= clampedLeft || clampedBottom <= clampedTop)
    {
        return;
    }

    const size_t rowBytes = static_cast<size_t>(clampedRight - clampedLeft) * 4;
    for (int y = clampedTop; y < clampedBottom; ++y)
    {
        // source 是整幅位图：行号与列偏移都按绝对坐标取，不减区域原点。
        const uint8_t* sourceRow = source + static_cast<size_t>(y) * sourcePitch +
                                   static_cast<size_t>(clampedLeft) * 4;
        uint8_t* row =
            m_pixels.data() + (static_cast<size_t>(y) * static_cast<size_t>(m_width) +
                               static_cast<size_t>(clampedLeft)) * 4;
        std::copy(sourceRow, sourceRow + rowBytes, row);
    }
    MarkDirty(clampedLeft, clampedTop, clampedRight, clampedBottom);
}

void BitmapLayer::MarkDirtyArea(int left, int top, int right, int bottom)
{
    left = std::clamp(left, 0, m_width);
    top = std::clamp(top, 0, m_height);
    right = std::clamp(right, 0, m_width);
    bottom = std::clamp(bottom, 0, m_height);
    if (right <= left || bottom <= top)
    {
        return;
    }
    MarkDirty(left, top, right, bottom);
}

void BitmapLayer::MarkDirty(int left, int top, int right, int bottom)
{
    // 版本号先自增：脏矩形是"要传哪一块"，版本号是"变过没有"，两者用途不同。
    ++m_revision;
    if (!m_hasThumbnailDirty)
    {
        m_thumbnailDirtyLeft = left;
        m_thumbnailDirtyTop = top;
        m_thumbnailDirtyRight = right;
        m_thumbnailDirtyBottom = bottom;
        m_hasThumbnailDirty = true;
    }
    else
    {
        m_thumbnailDirtyLeft = std::min(m_thumbnailDirtyLeft, left);
        m_thumbnailDirtyTop = std::min(m_thumbnailDirtyTop, top);
        m_thumbnailDirtyRight = std::max(m_thumbnailDirtyRight, right);
        m_thumbnailDirtyBottom = std::max(m_thumbnailDirtyBottom, bottom);
    }
    if (!m_hasDirty)
    {
        m_dirtyLeft = left;
        m_dirtyTop = top;
        m_dirtyRight = right;
        m_dirtyBottom = bottom;
        m_hasDirty = true;
        return;
    }

    m_dirtyLeft = std::min(m_dirtyLeft, left);
    m_dirtyTop = std::min(m_dirtyTop, top);
    m_dirtyRight = std::max(m_dirtyRight, right);
    m_dirtyBottom = std::max(m_dirtyBottom, bottom);
}

namespace
{
    struct ThumbnailLayout
    {
        int width = 0;
        int height = 0;
        int extent = 0;
        int targetWidth = 0;
        int targetHeight = 0;
        int originX = 0;
        int originY = 0;
    };

    ThumbnailLayout ComputeThumbnailLayout(int width, int height, int extent)
    {
        ThumbnailLayout layout;
        layout.width = width;
        layout.height = height;
        layout.extent = extent;
        if (extent <= 0 || width <= 0 || height <= 0)
        {
            return layout;
        }
        // 等比缩到正方形里再居中：宽画布上下留透明边，而不是被拉成方的。
        const float fit = std::min(static_cast<float>(extent) / static_cast<float>(width),
                                   static_cast<float>(extent) / static_cast<float>(height));
        layout.targetWidth =
            std::clamp(static_cast<int>(std::lround(static_cast<double>(width) * fit)), 1, extent);
        layout.targetHeight =
            std::clamp(static_cast<int>(std::lround(static_cast<double>(height) * fit)), 1, extent);
        layout.originX = (extent - layout.targetWidth) / 2;
        layout.originY = (extent - layout.targetHeight) / 2;
        return layout;
    }

    // 缩略图格子对应的源像素范围（右下开区间）。
    void ThumbnailSourceRect(const ThumbnailLayout& layout, int tx, int ty, int& left, int& top,
                             int& right, int& bottom)
    {
        left = tx * layout.width / layout.targetWidth;
        right = std::max(left + 1, (tx + 1) * layout.width / layout.targetWidth);
        top = ty * layout.height / layout.targetHeight;
        bottom = std::max(top + 1, (ty + 1) * layout.height / layout.targetHeight);
    }

    void SampleThumbnailCell(const uint8_t* pixels, const ThumbnailLayout& layout, int tx, int ty,
                             uint8_t* target)
    {
        int srcLeft = 0;
        int srcTop = 0;
        int srcRight = 0;
        int srcBottom = 0;
        ThumbnailSourceRect(layout, tx, ty, srcLeft, srcTop, srcRight, srcBottom);

        uint32_t sumRed = 0;
        uint32_t sumGreen = 0;
        uint32_t sumBlue = 0;
        uint32_t sumAlpha = 0;
        uint32_t peakAlpha = 0;
        // 每个格子固定取 4×4 个点：格子再大也不会变慢，2048² 的画布同样是 16 次采样。
        constexpr int kSamples = 4;
        for (int sy = 0; sy < kSamples; ++sy)
        {
            // 取格子的中点，避免每次都采到格子边缘的同一条线。
            const int pixelY = srcTop + (srcBottom - srcTop) * (2 * sy + 1) / (2 * kSamples);
            const uint8_t* row =
                pixels + static_cast<size_t>(pixelY) * static_cast<size_t>(layout.width) * 4;
            for (int sx = 0; sx < kSamples; ++sx)
            {
                const int pixelX =
                    srcLeft + (srcRight - srcLeft) * (2 * sx + 1) / (2 * kSamples);
                const uint8_t* texel = row + static_cast<size_t>(pixelX) * 4;
                const uint32_t alpha = texel[3];
                sumRed += static_cast<uint32_t>(texel[0]) * alpha;
                sumGreen += static_cast<uint32_t>(texel[1]) * alpha;
                sumBlue += static_cast<uint32_t>(texel[2]) * alpha;
                sumAlpha += alpha;
                peakAlpha = std::max(peakAlpha, alpha);
            }
        }

        if (sumAlpha == 0)
        {
            // 局部重算时这一格可能还留着上一次的颜色，必须显式清掉。
            target[0] = 0;
            target[1] = 0;
            target[2] = 0;
            target[3] = 0;
            return;
        }
        // 预乘累加后除以 alpha 总量，得到的是"这块区域的平均颜色"，
        // 直接平均 RGBA 会让半透明边缘偏暗。
        target[0] = static_cast<uint8_t>((sumRed + sumAlpha / 2) / sumAlpha);
        target[1] = static_cast<uint8_t>((sumGreen + sumAlpha / 2) / sumAlpha);
        target[2] = static_cast<uint8_t>((sumBlue + sumAlpha / 2) / sumAlpha);
        // alpha 取格子里最强的那一点，而不是平均值：1920 宽的画布缩到 64 时，
        // 一条 9 像素的笔迹只占格子的三百分之一，平均下来就看不见了；
        // 取峰值相当于问"这格有没有东西"，细线因此仍然画得出来。
        target[3] = static_cast<uint8_t>(peakAlpha);
    }
} // namespace

std::vector<uint8_t> MakeThumbnail(const BitmapLayer& source, int extent)
{
    std::vector<uint8_t> out;
    const int width = source.Width();
    const int height = source.Height();
    if (extent <= 0 || width <= 0 || height <= 0)
    {
        return out;
    }
    const ThumbnailLayout layout = ComputeThumbnailLayout(width, height, extent);
    out.assign(static_cast<size_t>(extent) * static_cast<size_t>(extent) * 4, 0);
    const uint8_t* pixels = source.Pixels();
    for (int ty = 0; ty < layout.targetHeight; ++ty)
    {
        for (int tx = 0; tx < layout.targetWidth; ++tx)
        {
            uint8_t* target = out.data() +
                              (static_cast<size_t>(layout.originY + ty) *
                                   static_cast<size_t>(extent) +
                               static_cast<size_t>(layout.originX + tx)) *
                                  4;
            SampleThumbnailCell(pixels, layout, tx, ty, target);
        }
    }
    return out;
}

gfx::Rect UpdateThumbnailRegion(const BitmapLayer& source, int extent, int left, int top,
                                int right, int bottom, std::vector<uint8_t>& target,
                                int* sampledCells)
{
    if (sampledCells != nullptr)
    {
        *sampledCells = 0;
    }
    const int width = source.Width();
    const int height = source.Height();
    if (extent <= 0 || width <= 0 || height <= 0 ||
        target.size() != static_cast<size_t>(extent) * static_cast<size_t>(extent) * 4u)
    {
        return {};
    }
    left = std::clamp(left, 0, width);
    top = std::clamp(top, 0, height);
    right = std::clamp(right, 0, width);
    bottom = std::clamp(bottom, 0, height);
    if (right <= left || bottom <= top)
    {
        return {};
    }

    const ThumbnailLayout layout = ComputeThumbnailLayout(width, height, extent);
    if (layout.targetWidth <= 0 || layout.targetHeight <= 0)
    {
        return {};
    }
    const uint8_t* pixels = source.Pixels();
    int firstX = layout.targetWidth;
    int firstY = layout.targetHeight;
    int lastX = -1;
    int lastY = -1;
    int updated = 0;
    for (int ty = 0; ty < layout.targetHeight; ++ty)
    {
        for (int tx = 0; tx < layout.targetWidth; ++tx)
        {
            int srcLeft = 0;
            int srcTop = 0;
            int srcRight = 0;
            int srcBottom = 0;
            ThumbnailSourceRect(layout, tx, ty, srcLeft, srcTop, srcRight, srcBottom);
            // 只重算采样范围与脏区相交的格子。格子里的 4×4 个采样点都在脏区外时
            // 重算结果也不会变，多算一次是安全的；漏掉相交的格子才会留下旧颜色。
            if (srcRight <= left || srcLeft >= right || srcBottom <= top || srcTop >= bottom)
            {
                continue;
            }
            uint8_t* dst = target.data() +
                           (static_cast<size_t>(layout.originY + ty) *
                                static_cast<size_t>(extent) +
                            static_cast<size_t>(layout.originX + tx)) *
                               4;
            SampleThumbnailCell(pixels, layout, tx, ty, dst);
            firstX = std::min(firstX, tx);
            firstY = std::min(firstY, ty);
            lastX = std::max(lastX, tx);
            lastY = std::max(lastY, ty);
            ++updated;
        }
    }
    if (lastX < firstX || lastY < firstY)
    {
        return {};
    }
    if (sampledCells != nullptr)
    {
        *sampledCells = updated;
    }
    return { static_cast<float>(layout.originX + firstX),
             static_cast<float>(layout.originY + firstY),
             static_cast<float>(layout.originX + lastX + 1),
             static_cast<float>(layout.originY + lastY + 1) };
}

} // namespace paint
