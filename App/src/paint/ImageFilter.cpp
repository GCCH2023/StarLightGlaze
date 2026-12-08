#include "paint/ImageFilter.h"

#include "paint/SelectionMask.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>
#include <vector>

namespace paint
{
namespace
{

const uint8_t* PixelAt(const BitmapLayer& layer, int x, int y)
{
    return layer.Pixels() + static_cast<size_t>(y) * layer.RowPitch() + static_cast<size_t>(x) * 4;
}

uint8_t* PixelAt(BitmapLayer& layer, int x, int y)
{
    return layer.WritablePixels() + static_cast<size_t>(y) * layer.RowPitch() +
           static_cast<size_t>(x) * 4;
}

uint8_t ToByte(float value)
{
    return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 255.0f)));
}

void RgbToHsl(float r, float g, float b, float& h, float& s, float& l)
{
    const float maximum = std::max({ r, g, b });
    const float minimum = std::min({ r, g, b });
    l = (maximum + minimum) * 0.5f;
    if (maximum <= minimum)
    {
        h = 0.0f;
        s = 0.0f;
        return;
    }
    const float delta = maximum - minimum;
    s = l > 0.5f ? delta / (2.0f - maximum - minimum) : delta / (maximum + minimum);
    if (maximum == r)
    {
        h = (g - b) / delta + (g < b ? 6.0f : 0.0f);
    }
    else if (maximum == g)
    {
        h = (b - r) / delta + 2.0f;
    }
    else
    {
        h = (r - g) / delta + 4.0f;
    }
    h /= 6.0f;
}

float HueToChannel(float p, float q, float t)
{
    if (t < 0.0f)
    {
        t += 1.0f;
    }
    if (t > 1.0f)
    {
        t -= 1.0f;
    }
    if (t < 1.0f / 6.0f)
    {
        return p + (q - p) * 6.0f * t;
    }
    if (t < 0.5f)
    {
        return q;
    }
    if (t < 2.0f / 3.0f)
    {
        return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    }
    return p;
}

void HslToRgb(float h, float s, float l, float& r, float& g, float& b)
{
    if (s <= 0.0f)
    {
        r = l;
        g = l;
        b = l;
        return;
    }
    const float q = l < 0.5f ? l * (1.0f + s) : l + s - l * s;
    const float p = 2.0f * l - q;
    r = HueToChannel(p, q, h + 1.0f / 3.0f);
    g = HueToChannel(p, q, h);
    b = HueToChannel(p, q, h - 1.0f / 3.0f);
}

void ReportProgress(const core::TaskProgressCallback& progress, float value)
{
    if (progress)
    {
        progress(value);
    }
}

// 逐像素映射的公共骨架：map 拿到源/目标像素指针，只负责写 4 个字节。
template <typename Map>
bool MapPixels(const BitmapLayer& source, BitmapLayer& out, Map map,
               const core::CancellationToken& token,
               const core::TaskProgressCallback& progress)
{
    token.ThrowIfCancellationRequested();
    ReportProgress(progress, 0.0f);
    const int width = source.Width();
    const int height = source.Height();
    if (width <= 0 || height <= 0 || !out.Reset(width, height))
    {
        return false;
    }
    if (source.Pixels() == nullptr)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }
    for (int y = 0; y < height; ++y)
    {
        token.ThrowIfCancellationRequested();
        const uint8_t* sourceRow = PixelAt(source, 0, y);
        uint8_t* destinationRow = PixelAt(out, 0, y);
        for (int x = 0; x < width; ++x)
        {
            map(sourceRow + static_cast<size_t>(x) * 4, destinationRow + static_cast<size_t>(x) * 4);
        }
        ReportProgress(progress, static_cast<float>(y + 1) / static_cast<float>(height));
    }
    return true;
}

bool ApplyBrightnessContrast(const BitmapLayer& source, int brightness, int contrast,
                             BitmapLayer& out, const core::CancellationToken& token,
                             const core::TaskProgressCallback& progress)
{
    // 经典公式里的参数域是 -255..255，界面上的 -100..100 按 2.55 换算。
    const float amount = std::clamp(contrast, -100, 100) * 2.55f;
    const float offset = std::clamp(brightness, -100, 100) * 2.55f;
    const float factor = (259.0f * (amount + 255.0f)) / (255.0f * (259.0f - amount));
    return MapPixels(source, out, [factor, offset](const uint8_t* s, uint8_t* d) {
        for (int i = 0; i < 3; ++i)
        {
            d[i] = ToByte(factor * (static_cast<float>(s[i]) - 128.0f) + 128.0f + offset);
        }
        d[3] = s[3];
    }, token, progress);
}

bool ApplyHueSaturation(const BitmapLayer& source, int hueShift, int saturation, BitmapLayer& out,
                        const core::CancellationToken& token,
                        const core::TaskProgressCallback& progress)
{
    const float hueOffset = static_cast<float>(std::clamp(hueShift, -180, 180)) / 360.0f;
    const float saturationScale = 1.0f + static_cast<float>(std::clamp(saturation, -100, 100)) / 100.0f;
    return MapPixels(source, out, [hueOffset, saturationScale](const uint8_t* s, uint8_t* d) {
        float h = 0.0f;
        float sat = 0.0f;
        float l = 0.0f;
        RgbToHsl(static_cast<float>(s[0]) / 255.0f, static_cast<float>(s[1]) / 255.0f,
                 static_cast<float>(s[2]) / 255.0f, h, sat, l);
        h += hueOffset;
        h -= std::floor(h);
        sat = std::clamp(sat * saturationScale, 0.0f, 1.0f);
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;
        HslToRgb(h, sat, l, r, g, b);
        d[0] = ToByte(r * 255.0f);
        d[1] = ToByte(g * 255.0f);
        d[2] = ToByte(b * 255.0f);
        d[3] = s[3];
    }, token, progress);
}

bool ApplyInvert(const BitmapLayer& source, BitmapLayer& out,
                 const core::CancellationToken& token,
                 const core::TaskProgressCallback& progress)
{
    return MapPixels(source, out, [](const uint8_t* s, uint8_t* d) {
        d[0] = static_cast<uint8_t>(255 - s[0]);
        d[1] = static_cast<uint8_t>(255 - s[1]);
        d[2] = static_cast<uint8_t>(255 - s[2]);
        d[3] = s[3];
    }, token, progress);
}

// 三遍盒式模糊对应的窗宽：按标准差反推，奇数窗宽保证核对称。
void BoxSizesForGauss(float sigma, int sizes[3])
{
    constexpr float n = 3.0f;
    const float ideal = std::sqrt((12.0f * sigma * sigma / n) + 1.0f);
    int lower = static_cast<int>(std::floor(ideal));
    if (lower % 2 == 0)
    {
        --lower;
    }
    lower = std::max(lower, 1);
    const int upper = lower + 2;
    const float fraction =
        (12.0f * sigma * sigma - n * lower * lower - 4.0f * n * lower - 3.0f * n) /
        (-4.0f * lower - 4.0f);
    const int split = std::clamp(static_cast<int>(std::lround(fraction)), 0, 3);
    for (int i = 0; i < 3; ++i)
    {
        sizes[i] = i < split ? lower : upper;
    }
}

// 横向一维盒式模糊。数据始终是预乘 alpha 的 RGBA8，窗口在边缘处复制最外像素。
void BoxBlurHorizontal(const uint8_t* source, uint8_t* destination, int width, int height,
                       int radius, const core::CancellationToken& token,
                       const core::TaskProgressCallback& progress)
{
    const int window = radius * 2 + 1;
    for (int y = 0; y < height; ++y)
    {
        token.ThrowIfCancellationRequested();
        const uint8_t* row = source + static_cast<size_t>(y) * static_cast<size_t>(width) * 4;
        uint8_t* target = destination + static_cast<size_t>(y) * static_cast<size_t>(width) * 4;
        int64_t sum[4] = { 0, 0, 0, 0 };
        for (int i = -radius; i <= radius; ++i)
        {
            const uint8_t* pixel = row + static_cast<size_t>(std::clamp(i, 0, width - 1)) * 4;
            for (int c = 0; c < 4; ++c)
            {
                sum[c] += pixel[c];
            }
        }
        for (int x = 0; x < width; ++x)
        {
            for (int c = 0; c < 4; ++c)
            {
                target[static_cast<size_t>(x) * 4 + c] =
                    static_cast<uint8_t>((sum[c] + window / 2) / window);
            }
            const uint8_t* leaving =
                row + static_cast<size_t>(std::clamp(x - radius, 0, width - 1)) * 4;
            const uint8_t* entering =
                row + static_cast<size_t>(std::clamp(x + radius + 1, 0, width - 1)) * 4;
            for (int c = 0; c < 4; ++c)
            {
                sum[c] += entering[c] - leaving[c];
            }
        }
        ReportProgress(progress, static_cast<float>(y + 1) / static_cast<float>(height));
    }
}

// 纵向一维盒式模糊。straight 为 true 时顺带把预乘结果还原成直通 alpha，
// 直接用窗口和做除法，比先取整再还原少一次误差放大。
void BoxBlurVertical(const uint8_t* source, uint8_t* destination, int width, int height,
                     int radius, bool straight, const core::CancellationToken& token,
                     const core::TaskProgressCallback& progress)
{
    const int window = radius * 2 + 1;
    const size_t rowBytes = static_cast<size_t>(width) * 4;
    for (int x = 0; x < width; ++x)
    {
        token.ThrowIfCancellationRequested();
        int64_t sum[4] = { 0, 0, 0, 0 };
        for (int i = -radius; i <= radius; ++i)
        {
            const uint8_t* pixel =
                source + static_cast<size_t>(std::clamp(i, 0, height - 1)) * rowBytes +
                static_cast<size_t>(x) * 4;
            for (int c = 0; c < 4; ++c)
            {
                sum[c] += pixel[c];
            }
        }
        uint8_t* column = destination + static_cast<size_t>(x) * 4;
        for (int y = 0; y < height; ++y)
        {
            uint8_t* target = column + static_cast<size_t>(y) * rowBytes;
            if (straight)
            {
                // 窗口内的 alpha 足以还原颜色；全透明处直接写 0。
                if (sum[3] > 0)
                {
                    for (int c = 0; c < 3; ++c)
                    {
                        target[c] = static_cast<uint8_t>(
                            std::clamp<int64_t>((sum[c] * 255 + sum[3] / 2) / sum[3], 0, 255));
                    }
                }
                else
                {
                    target[0] = 0;
                    target[1] = 0;
                    target[2] = 0;
                }
                target[3] = static_cast<uint8_t>((sum[3] + window / 2) / window);
            }
            else
            {
                for (int c = 0; c < 4; ++c)
                {
                    target[c] = static_cast<uint8_t>((sum[c] + window / 2) / window);
                }
            }
            const uint8_t* leaving =
                source + static_cast<size_t>(std::clamp(y - radius, 0, height - 1)) * rowBytes +
                static_cast<size_t>(x) * 4;
            const uint8_t* entering =
                source + static_cast<size_t>(std::clamp(y + radius + 1, 0, height - 1)) * rowBytes +
                static_cast<size_t>(x) * 4;
            for (int c = 0; c < 4; ++c)
            {
                sum[c] += entering[c] - leaving[c];
            }
        }
        ReportProgress(progress, static_cast<float>(x + 1) / static_cast<float>(width));
    }
}

bool ApplyGaussianBlur(const BitmapLayer& source, float blurRadius, BitmapLayer& out,
                       const core::CancellationToken& token,
                       const core::TaskProgressCallback& progress)
{
    token.ThrowIfCancellationRequested();
    ReportProgress(progress, 0.0f);
    const int width = source.Width();
    const int height = source.Height();
    if (width <= 0 || height <= 0)
    {
        return false;
    }
    const float radius = std::clamp(blurRadius, 0.0f, static_cast<float>(kMaxBlurRadius));
    const float sigma = radius * 0.5f;
    if (!out.Reset(width, height))
    {
        return false;
    }
    if (sigma < 0.25f || source.Pixels() == nullptr)
    {
        if (source.Pixels() != nullptr)
        {
            token.ThrowIfCancellationRequested();
            std::memcpy(out.WritablePixels(), source.Pixels(),
                        static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
        }
        ReportProgress(progress, 1.0f);
        return true;
    }

    const auto reportStage = [&progress](float begin, float end, float value)
    {
        value = std::clamp(value, 0.0f, 1.0f);
        if (value <= 0.0f)
        {
            ReportProgress(progress, begin);
        }
        else if (value >= 1.0f)
        {
            ReportProgress(progress, end);
        }
        else
        {
            ReportProgress(progress, begin + (end - begin) * value);
        }
    };

    int sizes[3] = { 1, 1, 1 };
    BoxSizesForGauss(sigma, sizes);
    const size_t bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    std::vector<uint8_t> current;
    std::vector<uint8_t> scratch;
    try
    {
        current.resize(bytes);
        scratch.resize(bytes);
    }
    catch (const std::bad_alloc&)
    {
        return false;
    }

    // 先转成预乘 alpha：透明像素的 RGB 没有意义，平滑时必须按权重一起衰减。
    const uint8_t* sourcePixels = source.Pixels();
    for (size_t i = 0; i < bytes; i += 4)
    {
        if ((i & 0xFFFFu) == 0)
        {
            token.ThrowIfCancellationRequested();
            reportStage(0.0f, 0.15f, static_cast<float>(i) / static_cast<float>(bytes));
        }
        const uint32_t alpha = sourcePixels[i + 3];
        for (int c = 0; c < 3; ++c)
        {
            current[i + c] =
                static_cast<uint8_t>((static_cast<uint32_t>(sourcePixels[i + c]) * alpha + 127) / 255);
        }
        current[i + 3] = static_cast<uint8_t>(alpha);
    }
    reportStage(0.0f, 0.15f, 1.0f);

    if (sizes[0] <= 1 && sizes[1] <= 1 && sizes[2] <= 1)
    {
        BoxBlurVertical(current.data(), out.WritablePixels(), width, height, 0, true, token,
                        [&progress, &reportStage](float value) { reportStage(0.15f, 1.0f, value); });
        ReportProgress(progress, 1.0f);
        return true;
    }

    for (int pass = 0; pass < 3; ++pass)
    {
        token.ThrowIfCancellationRequested();
        const int boxRadius = (sizes[pass] - 1) / 2;
        const float begin = 0.15f + 0.85f * static_cast<float>(pass) / 3.0f;
        const float end = 0.15f + 0.85f * static_cast<float>(pass + 1) / 3.0f;
        if (boxRadius <= 0)
        {
            reportStage(begin, end, 1.0f);
            continue;
        }
        const float middle = (begin + end) * 0.5f;
        const bool last = pass == 2;
        BoxBlurHorizontal(current.data(), scratch.data(), width, height, boxRadius, token,
                          [&progress, &reportStage, begin, middle](float value)
                          {
                              reportStage(begin, middle, value);
                          });
        if (last)
        {
            BoxBlurVertical(scratch.data(), out.WritablePixels(), width, height, boxRadius, true,
                            token, [&progress, &reportStage, middle, end](float value)
                            {
                                reportStage(middle, end, value);
                            });
        }
        else
        {
            BoxBlurVertical(scratch.data(), current.data(), width, height, boxRadius, false, token,
                            [&progress, &reportStage, middle, end](float value)
                            {
                                reportStage(middle, end, value);
                            });
        }
    }
    ReportProgress(progress, 1.0f);
    return true;
}

// 两遍倒角距离变换：先把目标像素记为 0，再正向/反向各扫一遍，
// 得到每个像素到最近目标像素的近似欧氏距离。对 1~100px 的描边足够稳。
void DistanceTransform(const std::vector<uint8_t>& mask, uint8_t target, int width, int height,
                       const core::CancellationToken& token, std::vector<float>& distance,
                       float progressStart, float progressEnd,
                       const core::TaskProgressCallback& progress)
{
    constexpr float kInfinity = 1.0e9f;
    constexpr float kDiagonal = 1.41421356f;
    distance.assign(static_cast<size_t>(width) * static_cast<size_t>(height), kInfinity);
    for (size_t index = 0; index < mask.size(); ++index)
    {
        if (mask[index] == target)
        {
            distance[index] = 0.0f;
        }
    }

    for (int y = 0; y < height; ++y)
    {
        token.ThrowIfCancellationRequested();
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(width);
        for (int x = 0; x < width; ++x)
        {
            const size_t index = row + static_cast<size_t>(x);
            float value = distance[index];
            if (x > 0)
            {
                value = std::min(value, distance[index - 1] + 1.0f);
            }
            if (y > 0)
            {
                value = std::min(value, distance[index - static_cast<size_t>(width)] + 1.0f);
                if (x > 0)
                {
                    value = std::min(value,
                                     distance[index - static_cast<size_t>(width) - 1] + kDiagonal);
                }
                if (x + 1 < width)
                {
                    value = std::min(value,
                                     distance[index - static_cast<size_t>(width) + 1] + kDiagonal);
                }
            }
            distance[index] = value;
        }
        ReportProgress(progress,
                       progressStart + (progressEnd - progressStart) * 0.5f *
                                           static_cast<float>(y + 1) / static_cast<float>(height));
    }

    for (int y = height - 1; y >= 0; --y)
    {
        token.ThrowIfCancellationRequested();
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(width);
        for (int x = width - 1; x >= 0; --x)
        {
            const size_t index = row + static_cast<size_t>(x);
            float value = distance[index];
            if (x + 1 < width)
            {
                value = std::min(value, distance[index + 1] + 1.0f);
            }
            if (y + 1 < height)
            {
                value = std::min(value, distance[index + static_cast<size_t>(width)] + 1.0f);
                if (x + 1 < width)
                {
                    value = std::min(value,
                                     distance[index + static_cast<size_t>(width) + 1] + kDiagonal);
                }
                if (x > 0)
                {
                    value = std::min(value,
                                     distance[index + static_cast<size_t>(width) - 1] + kDiagonal);
                }
            }
            distance[index] = value;
        }
        const float fraction =
            1.0f - static_cast<float>(y) / static_cast<float>(std::max(height, 1));
        ReportProgress(progress,
                       progressStart + (progressEnd - progressStart) * (0.5f + 0.5f * fraction));
    }
}

bool ApplyOutline(const BitmapLayer& source, const SelectionMask* selection,
                  const FilterSettings& settings, BitmapLayer& out,
                  const core::CancellationToken& token,
                  const core::TaskProgressCallback& progress)
{
    token.ThrowIfCancellationRequested();
    if (settings.outlineOnly)
    {
        // 图像描边只需要描边像素，其余区域保持透明，之后合并进当前图层。
        if (!out.Reset(source.Width(), source.Height()))
        {
            return false;
        }
        out.Clear();
    }
    else if (!out.CopyFrom(source))
    {
        return false;
    }
    const int width = source.Width();
    const int height = source.Height();
    if (width <= 0 || height <= 0)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }
    const int outlineWidth = std::clamp(settings.outlineWidth, 0, kMaxOutlineWidth);
    if (outlineWidth <= 0)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }

    const bool useSelection =
        settings.outlineSelectionBoundary && selection != nullptr && !selection->Empty();
    std::vector<uint8_t> inside(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    const uint8_t* sourcePixels = source.Pixels();
    const int sourcePitch = source.RowPitch();
    bool hasContent = false;
    for (int y = 0; y < height; ++y)
    {
        token.ThrowIfCancellationRequested();
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(width);
        const uint8_t* sourceRow =
            sourcePixels + static_cast<size_t>(y) * static_cast<size_t>(sourcePitch);
        for (int x = 0; x < width; ++x)
        {
            uint8_t value = 0;
            if (useSelection)
            {
                value = selection->At(x, y) >= 128 ? 1 : 0;
            }
            else
            {
                value = sourceRow[static_cast<size_t>(x) * 4 + 3] > 0 ? 1 : 0;
            }
            inside[row + static_cast<size_t>(x)] = value;
            hasContent = hasContent || value != 0;
        }
    }
    if (!hasContent)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }

    const bool needInsideDistance = settings.outlinePosition != OutlinePosition::Inside;
    const bool needOutsideDistance = settings.outlinePosition != OutlinePosition::Outside;
    std::vector<float> distanceToInside;
    std::vector<float> distanceToOutside;
    if (needInsideDistance)
    {
        DistanceTransform(inside, 1, width, height, token, distanceToInside, 0.0f,
                          needOutsideDistance ? 0.4f : 0.8f, progress);
    }
    if (needOutsideDistance)
    {
        DistanceTransform(inside, 0, width, height, token, distanceToOutside,
                          needInsideDistance ? 0.4f : 0.0f, 0.8f, progress);
    }

    uint8_t* target = out.WritablePixels();
    const int targetPitch = out.RowPitch();
    const float halfWidth = static_cast<float>(outlineWidth) * 0.5f;
    const gfx::Color& color = settings.outlineColor;
    for (int y = 0; y < height; ++y)
    {
        token.ThrowIfCancellationRequested();
        const size_t row = static_cast<size_t>(y) * static_cast<size_t>(width);
        for (int x = 0; x < width; ++x)
        {
            const size_t index = row + static_cast<size_t>(x);
            float coverage = 0.0f;
            if (settings.outlinePosition == OutlinePosition::Outside)
            {
                if (inside[index] == 0)
                {
                    coverage = std::clamp(static_cast<float>(outlineWidth) -
                                              distanceToInside[index] + 1.0f,
                                          0.0f, 1.0f);
                }
            }
            else if (settings.outlinePosition == OutlinePosition::Inside)
            {
                if (inside[index] != 0)
                {
                    coverage = std::clamp(static_cast<float>(outlineWidth) -
                                              distanceToOutside[index] + 1.0f,
                                          0.0f, 1.0f);
                }
            }
            else
            {
                const float signedDistance =
                    inside[index] != 0 ? distanceToOutside[index] : -distanceToInside[index];
                coverage = std::clamp(halfWidth - std::fabs(signedDistance) + 1.0f, 0.0f, 1.0f);
            }
            if (coverage <= 0.0f)
            {
                continue;
            }

            const float sourceAlpha = color.a * coverage;
            if (sourceAlpha <= 0.0f)
            {
                continue;
            }
            uint8_t* pixel =
                target + static_cast<size_t>(y) * static_cast<size_t>(targetPitch) +
                static_cast<size_t>(x) * 4;
            const float destinationAlpha = static_cast<float>(pixel[3]) / 255.0f;
            const float outAlpha = sourceAlpha + destinationAlpha * (1.0f - sourceAlpha);
            if (outAlpha <= 0.0001f)
            {
                pixel[0] = pixel[1] = pixel[2] = pixel[3] = 0;
                continue;
            }
            const float channels[3] = { color.r, color.g, color.b };
            for (int channel = 0; channel < 3; ++channel)
            {
                const float destination =
                    static_cast<float>(pixel[channel]) / 255.0f;
                const float value =
                    (channels[channel] * sourceAlpha +
                     destination * destinationAlpha * (1.0f - sourceAlpha)) /
                    outAlpha;
                pixel[channel] =
                    static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
            }
            pixel[3] = static_cast<uint8_t>(std::lround(std::clamp(outAlpha, 0.0f, 1.0f) * 255.0f));
        }
        ReportProgress(progress,
                       0.8f + 0.2f * static_cast<float>(y + 1) / static_cast<float>(height));
    }
    return true;
}

} // namespace

bool ApplyFilter(const BitmapLayer& source, const FilterSettings& settings, BitmapLayer& out,
                 const core::CancellationToken& token,
                 const core::TaskProgressCallback& progress,
                 const SelectionMask* selection)
{
    switch (settings.kind)
    {
    case FilterKind::BrightnessContrast:
        return ApplyBrightnessContrast(source, settings.brightness, settings.contrast, out, token,
                                       progress);
    case FilterKind::HueSaturation:
        return ApplyHueSaturation(source, settings.hueShift, settings.saturation, out, token,
                                  progress);
    case FilterKind::Invert:
        return ApplyInvert(source, out, token, progress);
    case FilterKind::GaussianBlur:
        return ApplyGaussianBlur(source, settings.blurRadius, out, token, progress);
    case FilterKind::Outline:
        return ApplyOutline(source, selection, settings, out, token, progress);
    }
    return false;
}

} // namespace paint
