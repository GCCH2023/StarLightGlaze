#include "paint/ImageTransform.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace paint
{
namespace
{

void ReportProgress(const core::TaskProgressCallback& progress, float value)
{
    if (progress)
    {
        progress(value);
    }
}

const uint8_t* PixelAt(const BitmapLayer& layer, int x, int y)
{
    return layer.Pixels() + static_cast<size_t>(y) * layer.RowPitch() + static_cast<size_t>(x) * 4;
}

uint8_t* PixelAt(BitmapLayer& layer, int x, int y)
{
    return layer.WritablePixels() + static_cast<size_t>(y) * layer.RowPitch() +
           static_cast<size_t>(x) * 4;
}

// 四邻域双线性取值，颜色按 alpha 预乘后再插值：透明像素不会把边缘拉黑。
void SampleBilinear(const BitmapLayer& source, float sourceX, float sourceY, uint8_t* destination)
{
    const int width = source.Width();
    const int height = source.Height();
    const int x0 = std::clamp(static_cast<int>(std::floor(sourceX)), 0, width - 1);
    const int y0 = std::clamp(static_cast<int>(std::floor(sourceY)), 0, height - 1);
    const int x1 = std::min(x0 + 1, width - 1);
    const int y1 = std::min(y0 + 1, height - 1);
    const float fx = std::clamp(sourceX - static_cast<float>(x0), 0.0f, 1.0f);
    const float fy = std::clamp(sourceY - static_cast<float>(y0), 0.0f, 1.0f);
    const uint8_t* corners[4] = {
        PixelAt(source, x0, y0), PixelAt(source, x1, y0),
        PixelAt(source, x0, y1), PixelAt(source, x1, y1),
    };
    const float weights[4] = {
        (1.0f - fx) * (1.0f - fy), fx * (1.0f - fy), (1.0f - fx) * fy, fx * fy,
    };
    float channels[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    for (int c = 0; c < 4; ++c)
    {
        const float alpha = static_cast<float>(corners[c][3]) / 255.0f;
        for (int channel = 0; channel < 3; ++channel)
        {
            channels[channel] += static_cast<float>(corners[c][channel]) * alpha * weights[c];
        }
        channels[3] += static_cast<float>(corners[c][3]) * weights[c];
    }
    const float alpha = channels[3];
    if (alpha <= 0.5f)
    {
        destination[0] = 0;
        destination[1] = 0;
        destination[2] = 0;
        destination[3] = 0;
        return;
    }
    const float inverse = 255.0f / alpha;
    for (int channel = 0; channel < 3; ++channel)
    {
        destination[channel] = static_cast<uint8_t>(
            std::lround(std::clamp(channels[channel] * inverse, 0.0f, 255.0f)));
    }
    destination[3] = static_cast<uint8_t>(std::lround(std::clamp(alpha, 0.0f, 255.0f)));
}

// 逐像素的一次映射：mapPixel 给出目标像素对应的源图浮点坐标，再双线性取值。
// 目标尺寸与源图无像素时就是分配一张透明位图。
bool TransformPixels(const BitmapLayer& source, int width, int height, BitmapLayer& out,
                     void (*mapPixel)(int x, int y, int sourceWidth, int sourceHeight,
                                      float& sourceX, float& sourceY),
                     const core::CancellationToken& token,
                     const core::TaskProgressCallback& progress)
{
    token.ThrowIfCancellationRequested();
    ReportProgress(progress, 0.0f);
    if (width <= 0 || height <= 0 || !out.Reset(width, height))
    {
        return false;
    }
    const int sourceWidth = source.Width();
    const int sourceHeight = source.Height();
    if (sourceWidth <= 0 || sourceHeight <= 0 || source.Pixels() == nullptr)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }
    for (int y = 0; y < height; ++y)
    {
        token.ThrowIfCancellationRequested();
        uint8_t* destinationRow = PixelAt(out, 0, y);
        for (int x = 0; x < width; ++x)
        {
            float sourceX = 0.0f;
            float sourceY = 0.0f;
            mapPixel(x, y, sourceWidth, sourceHeight, sourceX, sourceY);
            SampleBilinear(source, sourceX, sourceY, destinationRow + static_cast<size_t>(x) * 4);
        }
        ReportProgress(progress, static_cast<float>(y + 1) / static_cast<float>(height));
    }
    return true;
}

void MapRotateClockwise(int x, int y, int sourceWidth, int sourceHeight, float& sourceX,
                        float& sourceY)
{
    (void)sourceWidth;
    // 目标宽 = 源高、目标高 = 源宽：顺时针旋转把源图顶行送到目标右列。
    sourceX = static_cast<float>(y);
    sourceY = static_cast<float>(sourceHeight - 1 - x);
}

void MapRotateCounterClockwise(int x, int y, int sourceWidth, int sourceHeight, float& sourceX,
                               float& sourceY)
{
    (void)sourceHeight;
    sourceX = static_cast<float>(sourceWidth - 1 - y);
    sourceY = static_cast<float>(x);
}

void MapRotate180(int x, int y, int sourceWidth, int sourceHeight, float& sourceX,
                  float& sourceY)
{
    sourceX = static_cast<float>(sourceWidth - 1 - x);
    sourceY = static_cast<float>(sourceHeight - 1 - y);
}

void MapFlipHorizontal(int x, int y, int sourceWidth, int sourceHeight, float& sourceX,
                       float& sourceY)
{
    (void)sourceHeight;
    sourceX = static_cast<float>(sourceWidth - 1 - x);
    sourceY = static_cast<float>(y);
}

void MapFlipVertical(int x, int y, int sourceWidth, int sourceHeight, float& sourceX,
                     float& sourceY)
{
    (void)sourceWidth;
    sourceX = static_cast<float>(x);
    sourceY = static_cast<float>(sourceHeight - 1 - y);
}

} // namespace

bool ResampleLayer(const BitmapLayer& source, int width, int height, BitmapLayer& out,
                   const core::CancellationToken& token,
                   const core::TaskProgressCallback& progress)
{
    token.ThrowIfCancellationRequested();
    ReportProgress(progress, 0.0f);
    if (width <= 0 || height <= 0)
    {
        return false;
    }
    if (source.Width() == width && source.Height() == height)
    {
        const bool copied = out.CopyFrom(source);
        token.ThrowIfCancellationRequested();
        if (copied)
        {
            ReportProgress(progress, 1.0f);
        }
        return copied;
    }
    if (!out.Reset(width, height))
    {
        return false;
    }
    const int sourceWidth = source.Width();
    const int sourceHeight = source.Height();
    if (sourceWidth <= 0 || sourceHeight <= 0 || source.Pixels() == nullptr)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }
    const float scaleX = static_cast<float>(sourceWidth) / static_cast<float>(width);
    const float scaleY = static_cast<float>(sourceHeight) / static_cast<float>(height);
    for (int y = 0; y < height; ++y)
    {
        token.ThrowIfCancellationRequested();
        const float sourceY = (static_cast<float>(y) + 0.5f) * scaleY - 0.5f;
        uint8_t* destinationRow = PixelAt(out, 0, y);
        for (int x = 0; x < width; ++x)
        {
            const float sourceX = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
            SampleBilinear(source, sourceX, sourceY, destinationRow + static_cast<size_t>(x) * 4);
        }
        ReportProgress(progress, static_cast<float>(y + 1) / static_cast<float>(height));
    }
    return true;
}

bool ResizeCanvasLayer(const BitmapLayer& source, int width, int height, CanvasAnchor anchor,
                       BitmapLayer& out, const core::CancellationToken& token,
                       const core::TaskProgressCallback& progress)
{
    token.ThrowIfCancellationRequested();
    ReportProgress(progress, 0.0f);
    if (width <= 0 || height <= 0 || !out.Reset(width, height))
    {
        return false;
    }
    const int sourceWidth = source.Width();
    const int sourceHeight = source.Height();
    if (sourceWidth <= 0 || sourceHeight <= 0 || source.Pixels() == nullptr)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }

    const int column = static_cast<int>(anchor) % 3;
    const int row = static_cast<int>(anchor) / 3;
    const int offsetX =
        column == 0 ? 0 : (column == 1 ? (width - sourceWidth) / 2 : width - sourceWidth);
    const int offsetY =
        row == 0 ? 0 : (row == 1 ? (height - sourceHeight) / 2 : height - sourceHeight);
    const int left = std::max(offsetX, 0);
    const int top = std::max(offsetY, 0);
    const int right = std::min(offsetX + sourceWidth, width);
    const int bottom = std::min(offsetY + sourceHeight, height);
    if (right <= left || bottom <= top)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }
    const size_t bytes = static_cast<size_t>(right - left) * 4;
    for (int y = top; y < bottom; ++y)
    {
        token.ThrowIfCancellationRequested();
        const uint8_t* sourceRow =
            source.Pixels() + static_cast<size_t>(y - offsetY) * source.RowPitch() +
            static_cast<size_t>(left - offsetX) * 4;
        uint8_t* destinationRow = PixelAt(out, left, y);
        std::memcpy(destinationRow, sourceRow, bytes);
        ReportProgress(progress, static_cast<float>(y - top + 1) /
                                  static_cast<float>(bottom - top));
    }
    return true;
}

bool CropLayer(const BitmapLayer& source, int left, int top, int width, int height,
               BitmapLayer& out, const core::CancellationToken& token,
               const core::TaskProgressCallback& progress)
{
    token.ThrowIfCancellationRequested();
    ReportProgress(progress, 0.0f);
    if (width <= 0 || height <= 0 || !out.Reset(width, height))
    {
        return false;
    }
    const int sourceWidth = source.Width();
    const int sourceHeight = source.Height();
    if (sourceWidth <= 0 || sourceHeight <= 0 || source.Pixels() == nullptr)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }

    // 只复制裁剪框与源图的交集：裁剪框外的目标区域保持透明。
    const int sourceLeft = std::max(left, 0);
    const int sourceTop = std::max(top, 0);
    const int sourceRight = std::min(left + width, sourceWidth);
    const int sourceBottom = std::min(top + height, sourceHeight);
    if (sourceRight <= sourceLeft || sourceBottom <= sourceTop)
    {
        ReportProgress(progress, 1.0f);
        return true;
    }
    const size_t bytes = static_cast<size_t>(sourceRight - sourceLeft) * 4;
    for (int y = sourceTop; y < sourceBottom; ++y)
    {
        token.ThrowIfCancellationRequested();
        const uint8_t* sourceRow = source.Pixels() + static_cast<size_t>(y) * source.RowPitch() +
                                   static_cast<size_t>(sourceLeft) * 4;
        uint8_t* destinationRow = PixelAt(out, sourceLeft - left, y - top);
        std::memcpy(destinationRow, sourceRow, bytes);
        ReportProgress(progress, static_cast<float>(y - sourceTop + 1) /
                                  static_cast<float>(sourceBottom - sourceTop));
    }
    return true;
}

bool RotateLayer90(const BitmapLayer& source, bool clockwise, BitmapLayer& out,
                   const core::CancellationToken& token,
                   const core::TaskProgressCallback& progress)
{
    return TransformPixels(source, source.Height(), source.Width(), out,
                           clockwise ? MapRotateClockwise : MapRotateCounterClockwise, token,
                           progress);
}

bool RotateLayer180(const BitmapLayer& source, BitmapLayer& out,
                    const core::CancellationToken& token,
                    const core::TaskProgressCallback& progress)
{
    return TransformPixels(source, source.Width(), source.Height(), out, MapRotate180, token,
                           progress);
}

bool FlipLayerHorizontal(const BitmapLayer& source, BitmapLayer& out,
                         const core::CancellationToken& token,
                         const core::TaskProgressCallback& progress)
{
    return TransformPixels(source, source.Width(), source.Height(), out, MapFlipHorizontal, token,
                           progress);
}

bool FlipLayerVertical(const BitmapLayer& source, BitmapLayer& out,
                       const core::CancellationToken& token,
                       const core::TaskProgressCallback& progress)
{
    return TransformPixels(source, source.Width(), source.Height(), out, MapFlipVertical, token,
                           progress);
}

} // namespace paint
