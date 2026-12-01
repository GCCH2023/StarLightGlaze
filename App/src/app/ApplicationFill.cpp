#include "app/Application.h"

#include "core/Log.h"
#include "paint/BitmapLayer.h"
#include "paint/SelectionMask.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <new>
#include <utility>
#include <vector>

namespace app
{
namespace
{

int FillToleranceBytes(float tolerance)
{
    return static_cast<int>(
        std::lround(std::clamp(tolerance, 0.0f, 1.0f) * 255.0f));
}

// 连通区域：flags 与整幅文档一一对应，包围盒右下为开区间。
struct FloodRegion
{
    std::vector<uint8_t> flags;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
};

// 扫描线漫水：每次从栈里的种子点向左右扩成一条整行，再给上下两行
// 各自的连续匹配段压一个种子。clip 非空时选区外既不算匹配也不参与传播。
bool FloodRegionFrom(const paint::BitmapLayer& layer, const paint::SelectionMask* clip, int seedX,
                     int seedY, int tolerance, FloodRegion& out)
{
    const int width = layer.Width();
    const int height = layer.Height();
    if (width <= 0 || height <= 0 || seedX < 0 || seedY < 0 || seedX >= width ||
        seedY >= height)
    {
        return false;
    }
    const uint8_t* pixels = layer.Pixels();
    if (pixels == nullptr)
    {
        return false;
    }
    const auto inside = [clip](int x, int y)
    { return clip == nullptr || clip->CoverageAt(x, y) > 0.5f; };
    if (!inside(seedX, seedY))
    {
        return false;
    }

    const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
    try
    {
        out.flags.assign(pixelCount, uint8_t{ 0 });
    }
    catch (const std::bad_alloc&)
    {
        return false;
    }

    const size_t pitch = layer.RowPitch();
    const uint8_t* seed = pixels + static_cast<size_t>(seedY) * pitch +
                          static_cast<size_t>(seedX) * 4;
    const int seedR = seed[0];
    const int seedG = seed[1];
    const int seedB = seed[2];
    const int seedA = seed[3];

    const auto matches = [&](int x, int y)
    {
        const size_t index = static_cast<size_t>(y) * static_cast<size_t>(width) +
                             static_cast<size_t>(x);
        if (out.flags[index] != 0 || !inside(x, y))
        {
            return false;
        }
        const uint8_t* pixel = pixels + static_cast<size_t>(y) * pitch +
                               static_cast<size_t>(x) * 4;
        return std::abs(static_cast<int>(pixel[0]) - seedR) <= tolerance &&
               std::abs(static_cast<int>(pixel[1]) - seedG) <= tolerance &&
               std::abs(static_cast<int>(pixel[2]) - seedB) <= tolerance &&
               std::abs(static_cast<int>(pixel[3]) - seedA) <= tolerance;
    };

    struct SeedPoint
    {
        int x = 0;
        int y = 0;
    };
    std::vector<SeedPoint> stack;
    try
    {
        stack.push_back({ seedX, seedY });
    }
    catch (const std::bad_alloc&)
    {
        return false;
    }

    int left = width;
    int top = height;
    int right = 0;
    int bottom = 0;
    while (!stack.empty())
    {
        const SeedPoint point = stack.back();
        stack.pop_back();
        if (!matches(point.x, point.y))
        {
            continue;
        }
        int spanLeft = point.x;
        while (spanLeft > 0 && matches(spanLeft - 1, point.y))
        {
            --spanLeft;
        }
        int spanRight = point.x;
        while (spanRight + 1 < width && matches(spanRight + 1, point.y))
        {
            ++spanRight;
        }
        uint8_t* flagsRow = out.flags.data() + static_cast<size_t>(point.y) * width;
        std::fill(flagsRow + spanLeft, flagsRow + spanRight + 1, uint8_t{ 1 });
        left = std::min(left, spanLeft);
        right = std::max(right, spanRight + 1);
        top = std::min(top, point.y);
        bottom = std::max(bottom, point.y + 1);

        for (const int row : { point.y - 1, point.y + 1 })
        {
            if (row < 0 || row >= height)
            {
                continue;
            }
            bool inRun = false;
            for (int x = spanLeft; x <= spanRight; ++x)
            {
                if (matches(x, row))
                {
                    if (!inRun)
                    {
                        stack.push_back({ x, row });
                        inRun = true;
                    }
                }
                else
                {
                    inRun = false;
                }
            }
        }
    }

    if (right <= left || bottom <= top)
    {
        return false;
    }
    out.left = left;
    out.top = top;
    out.right = right;
    out.bottom = bottom;
    return true;
}

} // namespace

void Application::SelectByColorAt(float documentX, float documentY, bool add, bool subtract)
{
    if (m_document.Width() <= 0 || m_document.Height() <= 0)
    {
        return;
    }
    const int seedX = std::clamp(static_cast<int>(std::floor(documentX)), 0,
                                 m_document.Width() - 1);
    const int seedY = std::clamp(static_cast<int>(std::floor(documentY)), 0,
                                 m_document.Height() - 1);
    const int tolerance = FillToleranceBytes(m_state.fillTolerance);

    std::shared_ptr<paint::SelectionMask> mask = CreateSelectionMask();
    if (mask == nullptr)
    {
        SLG_LOG_WARN("magic wand failed: no memory");
        return;
    }

    const paint::BitmapLayer* pixels = ActiveLayerPixels();
    if (pixels == nullptr || pixels->Pixels() == nullptr)
    {
        // 没有像素的图层整层透明：点哪儿都是同一种颜色，等价于全选。
        mask->SelectAll();
    }
    else
    {
        FloodRegion region;
        if (!FloodRegionFrom(*pixels, nullptr, seedX, seedY, tolerance, region))
        {
            SLG_LOG_WARN("magic wand failed: flood at ({}, {})", seedX, seedY);
            return;
        }
        uint8_t* dest = mask->WritablePixels();
        for (size_t index = 0; index < region.flags.size(); ++index)
        {
            dest[index] = region.flags[index] != 0 ? 255 : 0;
        }
        mask->RefreshBounds();
    }

    // Shift 并选、Alt 减选都以当前选区为底；普通点击直接换掉旧选区。
    std::shared_ptr<paint::SelectionMask> result;
    const paint::SelectionMask* existing = CurrentSelection();
    if ((add || subtract) && existing != nullptr)
    {
        result = CreateSelectionMask();
        if (result == nullptr || !result->CopyFrom(*existing))
        {
            SLG_LOG_WARN("magic wand failed: no memory for combine");
            return;
        }
        if (add)
        {
            result->UnionWith(*mask);
        }
        else
        {
            result->Subtract(*mask);
        }
    }
    else if (subtract)
    {
        return;
    }
    else
    {
        result = std::move(mask);
    }

    const bool empty = result->Empty();
    SetSelection(std::move(result), true);
    SLG_LOG_INFO("magic wand: ({}, {}) tolerance {} -> {} ({})", seedX, seedY, tolerance,
                empty ? "empty" : "selection",
                add ? "add" : (subtract ? "subtract" : "replace"));
}

bool Application::FillRegionAt(float documentX, float documentY)
{
    if (m_document.Layers().empty())
    {
        return false;
    }
    const int active =
        std::clamp(m_document.ActiveLayer(), 0, static_cast<int>(m_document.Layers().size()) - 1);
    if (LayerEffectivelyLocked(active) || !LayerEffectivelyVisible(active))
    {
        return false;
    }
    if (m_document.Width() <= 0 || m_document.Height() <= 0)
    {
        return false;
    }
    const int seedX = std::clamp(static_cast<int>(std::floor(documentX)), 0,
                                 m_document.Width() - 1);
    const int seedY = std::clamp(static_cast<int>(std::floor(documentY)), 0,
                                 m_document.Height() - 1);

    // 填充是像素操作：矢量层先固化形状，再按缓存取色与写入。
    BakeVectorLayer(active);
    // 文字层先落成像素再取色，否则读到的只是上一次排版留下的空缓冲。
    FlattenTextLayer(active);
    paint::BitmapLayer* pixels = EnsureActiveLayerPixels();
    if (pixels == nullptr || pixels->Pixels() == nullptr)
    {
        SLG_LOG_WARN("bucket skipped: layer {} has no pixels", m_document.ActiveLayer());
        return false;
    }

    const paint::SelectionMask* selection = CurrentSelection();
    const int tolerance = FillToleranceBytes(m_state.fillTolerance);
    FloodRegion region;
    if (!FloodRegionFrom(*pixels, selection, seedX, seedY, tolerance, region))
    {
        SLG_LOG_INFO("bucket: nothing to fill at ({}, {})", seedX, seedY);
        return false;
    }

    // 备份只覆盖这一片：备份失败就不改像素，避免有改动却撤不回来。
    paint::BitmapLayer backup;
    if (!backup.GrowTo(region.left, region.top, region.right, region.bottom, *pixels))
    {
        SLG_LOG_WARN("bucket backup failed: fill skipped");
        return false;
    }

    const float srcAlpha = std::clamp(m_state.brushColor.a, 0.0f, 1.0f);
    const float srcR = std::clamp(m_state.brushColor.r, 0.0f, 1.0f) * 255.0f;
    const float srcG = std::clamp(m_state.brushColor.g, 0.0f, 1.0f) * 255.0f;
    const float srcB = std::clamp(m_state.brushColor.b, 0.0f, 1.0f) * 255.0f;
    const size_t pitch = pixels->RowPitch();
    uint8_t* data = pixels->WritablePixels();
    const int regionWidth = pixels->Width();
    for (int y = region.top; y < region.bottom; ++y)
    {
        const uint8_t* flagsRow =
            region.flags.data() + static_cast<size_t>(y) * regionWidth;
        uint8_t* row = data + static_cast<size_t>(y) * pitch;
        for (int x = region.left; x < region.right; ++x)
        {
            if (flagsRow[x] == 0)
            {
                continue;
            }
            const float coverage = selection != nullptr ? selection->CoverageAt(x, y) : 1.0f;
            const float alpha = srcAlpha * coverage;
            if (alpha <= 0.0f)
            {
                continue;
            }
            uint8_t* pixel = row + static_cast<size_t>(x) * 4;
            const float dstAlpha = static_cast<float>(pixel[3]) / 255.0f;
            const float outAlpha = alpha + dstAlpha * (1.0f - alpha);
            if (outAlpha <= 0.0f)
            {
                continue;
            }
            const float source[3] = { srcR, srcG, srcB };
            for (int channel = 0; channel < 3; ++channel)
            {
                const float value = (source[channel] * alpha +
                                     static_cast<float>(pixel[channel]) * dstAlpha *
                                         (1.0f - alpha)) /
                                    outAlpha;
                pixel[channel] = static_cast<uint8_t>(
                    std::lround(std::clamp(value, 0.0f, 255.0f)));
            }
            pixel[3] = static_cast<uint8_t>(std::lround(outAlpha * 255.0f));
        }
    }
    pixels->MarkDirtyArea(region.left, region.top, region.right, region.bottom);

    PixelPatch patch;
    patch.layerId = m_document.Layers()[static_cast<size_t>(active)].id;
    patch.left = region.left;
    patch.top = region.top;
    patch.right = region.right;
    patch.bottom = region.bottom;
    patch.before =
        backup.ReadArea(region.left - backup.OriginX(), region.top - backup.OriginY(),
                        region.right - backup.OriginX(), region.bottom - backup.OriginY());
    patch.after = pixels->ReadArea(region.left, region.top, region.right, region.bottom);
    if (!patch.before.empty() && patch.before != patch.after)
    {
        std::vector<PixelPatch> patches;
        patches.push_back(std::move(patch));
        RecordHistory(std::move(patches), L"油漆桶");
    }
    Invalidate();
    SLG_LOG_INFO("bucket: ({}, {}) tolerance {} filled {}x{}", seedX, seedY, tolerance,
                region.right - region.left, region.bottom - region.top);
    return true;
}

} // namespace app
