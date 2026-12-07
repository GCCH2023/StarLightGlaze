#include "app/ImageProcessing.h"

#include "app/Layer.h"
#include "paint/ImageTransform.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <utility>

namespace app
{
namespace
{

float MapProgress(float begin, float end, float value)
{
    value = std::clamp(value, 0.0f, 1.0f);
    if (value <= 0.0f)
    {
        return begin;
    }
    if (value >= 1.0f)
    {
        return end;
    }
    return begin + (end - begin) * value;
}

} // namespace

void CaptureDocumentTaskStamp(const Document& document, uint64_t generation,
                              uint64_t contentRevision,
                              const std::shared_ptr<paint::SelectionMask>& selection,
                              DocumentTaskStamp& stamp)
{
    stamp.generation = generation;
    stamp.contentRevision = contentRevision;
    stamp.width = document.Width();
    stamp.height = document.Height();
    stamp.layers = document.Layers();
    stamp.activeLayerId = 0;
    if (document.ActiveLayer() >= 0 &&
        document.ActiveLayer() < static_cast<int>(stamp.layers.size()))
    {
        stamp.activeLayerId = stamp.layers[static_cast<size_t>(document.ActiveLayer())].id;
    }
    stamp.pixelRevisions.clear();
    stamp.pixelRevisions.reserve(stamp.layers.size());
    for (const LayerItem& layer : stamp.layers)
    {
        stamp.pixelRevisions.push_back(layer.pixels ? layer.pixels->Revision() : 0);
    }
    stamp.selection = selection;
}

bool IsDocumentTaskStampCurrent(const Document& document, uint64_t generation,
                                uint64_t contentRevision,
                                const std::shared_ptr<paint::SelectionMask>& selection,
                                const DocumentTaskStamp& stamp)
{
    if (stamp.generation != generation || stamp.contentRevision != contentRevision ||
        stamp.width != document.Width() || stamp.height != document.Height() ||
        stamp.layers.size() != document.Layers().size() ||
        stamp.pixelRevisions.size() != document.Layers().size())
    {
        return false;
    }
    for (size_t i = 0; i < stamp.layers.size(); ++i)
    {
        const LayerItem& left = stamp.layers[i];
        const LayerItem& right = document.Layers()[i];
        const uint32_t revision = right.pixels ? right.pixels->Revision() : 0;
        if (left.id != right.id || left.kind != right.kind || left.group != right.group ||
            left.parent != right.parent || left.expanded != right.expanded ||
            left.visible != right.visible || left.locked != right.locked ||
            left.name != right.name || left.blend != right.blend || left.opacity != right.opacity ||
            left.pixels != right.pixels || left.text != right.text || left.shapes != right.shapes ||
            stamp.pixelRevisions[i] != revision)
        {
            return false;
        }
    }
    if (stamp.selection != selection)
    {
        if (!stamp.selection || !selection || !stamp.selection->SameAs(*selection))
        {
            return false;
        }
    }
    return true;
}

bool CaptureLayerFilter(const Document& document,
                        const std::shared_ptr<paint::SelectionMask>& selection,
                        const paint::FilterSettings& settings, FilterScope scope,
                        const paint::ImageData* composite, LayerFilterSnapshot& snapshot,
                        std::wstring& error)
{
    error.clear();
    const int active = document.ActiveLayer();
    if (active < 0 || active >= static_cast<int>(document.Layers().size()))
    {
        error = L"当前没有可应用滤镜的图层";
        return false;
    }
    const LayerItem& layer = document.Layers()[static_cast<size_t>(active)];
    // 图像描边允许当前图层还没有像素，先按文档尺寸造一张全透明底片。
    if (layer.pixels == nullptr && scope != FilterScope::ImageOutline)
    {
        error = L"空图层无需应用滤镜";
        return false;
    }
    if (layer.pixels != nullptr &&
        (layer.pixels->Width() != document.Width() || layer.pixels->Height() != document.Height()))
    {
        error = L"图层尺寸与文档不一致";
        return false;
    }

    auto before = std::make_shared<paint::BitmapLayer>();
    if (layer.pixels != nullptr)
    {
        if (!before->CopyFrom(*layer.pixels))
        {
            error = L"无法创建滤镜处理快照";
            return false;
        }
    }
    else
    {
        if (!before->Reset(document.Width(), document.Height()))
        {
            error = L"无法创建滤镜处理快照";
            return false;
        }
        before->Clear();
    }
    snapshot.layerId = layer.id;
    snapshot.settings = settings;
    snapshot.before = before;
    snapshot.selection = selection && !selection->Empty() ? selection : nullptr;

    if (scope == FilterScope::ImageOutline)
    {
        if (composite == nullptr || composite->Empty() ||
            composite->width != document.Width() || composite->height != document.Height())
        {
            error = L"图像没有可描边的可见内容";
            return false;
        }
        auto source = std::make_shared<paint::BitmapLayer>();
        if (!source->Reset(composite->width, composite->height))
        {
            error = L"无法创建图像描边快照";
            return false;
        }
        source->WriteArea(0, 0, composite->width, composite->height,
                          composite->pixels.data());
        snapshot.source = std::move(source);
        snapshot.selection = nullptr;
    }
    else
    {
        snapshot.source = std::move(before);
    }
    return true;
}

bool ComputeLayerFilter(const LayerFilterSnapshot& snapshot,
                        const core::CancellationToken& token, LayerFilterResult& result,
                        const core::TaskProgressCallback& progress)
{
    result.before.clear();
    result.after.clear();
    result.error.clear();
    result.historyLabel = snapshot.settings.outlineOnly
                              ? L"图像描边"
                              : (snapshot.settings.kind == paint::FilterKind::Outline ? L"描边"
                                                                                      : L"滤镜");
    result.revealLayer = snapshot.settings.outlineOnly;
    if (!snapshot.source)
    {
        result.error = L"滤镜处理快照无效";
        return false;
    }

    const auto report = [&progress](float value)
    {
        if (progress)
        {
            progress(value);
        }
    };
    const auto reportFilter = [&progress](float value)
    {
        if (progress)
        {
            progress(MapProgress(0.0f, 0.8f, value));
        }
    };
    report(0.0f);
    try
    {
        paint::BitmapLayer output;
        const paint::SelectionMask* outlineSelection =
            snapshot.settings.kind == paint::FilterKind::Outline ? snapshot.selection.get()
                                                                 : nullptr;
        if (!paint::ApplyFilter(*snapshot.source, snapshot.settings, output, token, reportFilter,
                                outlineSelection))
        {
            result.error = L"滤镜计算失败";
            return false;
        }
        reportFilter(1.0f);

        if (snapshot.settings.outlineOnly)
        {
            const paint::BitmapLayer& beforeLayer =
                snapshot.before ? *snapshot.before : *snapshot.source;
            paint::BitmapLayer merged;
            if (!merged.CopyFrom(beforeLayer))
            {
                result.error = L"无法创建图像描边合并缓冲";
                return false;
            }
            const uint8_t* overlay = output.Pixels();
            uint8_t* destination = merged.WritablePixels();
            const int width = output.Width();
            const int height = output.Height();
            for (int y = 0; y < height; ++y)
            {
                token.ThrowIfCancellationRequested();
                for (int x = 0; x < width; ++x)
                {
                    const size_t offset =
                        (static_cast<size_t>(y) * static_cast<size_t>(width) +
                         static_cast<size_t>(x)) *
                        4;
                    const float sourceAlpha =
                        static_cast<float>(overlay[offset + 3]) / 255.0f;
                    if (sourceAlpha <= 0.0f)
                    {
                        continue;
                    }
                    const float destinationAlpha =
                        static_cast<float>(destination[offset + 3]) / 255.0f;
                    const float outAlpha =
                        sourceAlpha + destinationAlpha * (1.0f - sourceAlpha);
                    if (outAlpha <= 0.0001f)
                    {
                        destination[offset + 0] = 0;
                        destination[offset + 1] = 0;
                        destination[offset + 2] = 0;
                        destination[offset + 3] = 0;
                        continue;
                    }
                    for (int channel = 0; channel < 3; ++channel)
                    {
                        const float value =
                            (static_cast<float>(overlay[offset + channel]) * sourceAlpha +
                             static_cast<float>(destination[offset + channel]) *
                                 destinationAlpha * (1.0f - sourceAlpha)) /
                            outAlpha;
                        destination[offset + channel] = static_cast<uint8_t>(
                            std::lround(std::clamp(value, 0.0f, 255.0f)));
                    }
                    destination[offset + 3] = static_cast<uint8_t>(
                        std::lround(std::clamp(outAlpha * 255.0f, 0.0f, 255.0f)));
                }
                report(MapProgress(0.8f, 0.95f,
                                   static_cast<float>(y + 1) / static_cast<float>(height)));
            }
            report(0.95f);
            result.before = beforeLayer.ReadArea(0, 0, beforeLayer.Width(),
                                                 beforeLayer.Height());
            token.ThrowIfCancellationRequested();
            result.after = merged.ReadArea(0, 0, merged.Width(), merged.Height());
            report(1.0f);
            return true;
        }

        uint8_t* target = output.WritablePixels();
        const uint8_t* source = snapshot.source->Pixels();
        // 描边自己决定选区边界与外侧范围，不能再按选区把结果裁回原图。
        if (snapshot.selection && snapshot.settings.kind != paint::FilterKind::Outline)
        {
            const paint::SelectionMask& selection = *snapshot.selection;
            for (int y = 0; y < output.Height(); ++y)
            {
                token.ThrowIfCancellationRequested();
                for (int x = 0; x < output.Width(); ++x)
                {
                    const size_t offset = (static_cast<size_t>(y) * output.Width() + x) * 4;
                    const int coverage = selection.At(x, y);
                    for (int channel = 0; channel < 4; ++channel)
                    {
                        target[offset + channel] = static_cast<uint8_t>(
                            (source[offset + channel] * (255 - coverage) +
                             target[offset + channel] * coverage + 127) / 255);
                    }
                }
                report(MapProgress(0.8f, 0.9f,
                                   static_cast<float>(y + 1) /
                                       static_cast<float>(output.Height())));
            }
        }

        report(0.9f);
        const paint::BitmapLayer& beforeLayer =
            snapshot.before ? *snapshot.before : *snapshot.source;
        result.before = beforeLayer.ReadArea(0, 0, beforeLayer.Width(),
                                             beforeLayer.Height());
        token.ThrowIfCancellationRequested();
        report(0.95f);
        result.after = output.ReadArea(0, 0, output.Width(), output.Height());
        report(1.0f);
        return true;
    }
    catch (const std::bad_alloc&)
    {
        result.error = L"滤镜处理所需内存不足";
        return false;
    }
}

bool CaptureDocumentTransform(const Document& document, int width, int height,
                              DocumentTransform transform, paint::CanvasAnchor anchor,
                              DocumentTransformSnapshot& snapshot, std::wstring& error,
                              int cropLeft, int cropTop)
{
    error.clear();
    snapshot.width = width;
    snapshot.height = height;
    snapshot.transform = transform;
    snapshot.anchor = anchor;
    snapshot.cropLeft = cropLeft;
    snapshot.cropTop = cropTop;
    snapshot.layers.clear();
    snapshot.layers.reserve(document.Layers().size());
    for (const LayerItem& layer : document.Layers())
    {
        if (layer.group || !layer.pixels)
        {
            snapshot.layers.push_back(nullptr);
            continue;
        }
        auto pixels = std::make_shared<paint::BitmapLayer>();
        if (!pixels->CopyFrom(*layer.pixels))
        {
            snapshot.layers.clear();
            error = L"无法创建图像变换快照";
            return false;
        }
        snapshot.layers.push_back(std::move(pixels));
    }
    return true;
}

bool ComputeDocumentTransform(const DocumentTransformSnapshot& snapshot,
                              const core::CancellationToken& token,
                              DocumentTransformResult& result,
                              const core::TaskProgressCallback& progress)
{
    result.width = snapshot.width;
    result.height = snapshot.height;
    result.layers.clear();
    result.error.clear();
    const auto report = [&progress](float value)
    {
        if (progress)
        {
            progress(value);
        }
    };
    report(0.0f);
    try
    {
        result.layers.reserve(snapshot.layers.size());
        const size_t layerCount = snapshot.layers.size();
        for (size_t index = 0; index < layerCount; ++index)
        {
            token.ThrowIfCancellationRequested();
            const float begin = static_cast<float>(index) / static_cast<float>(layerCount);
            const float end = static_cast<float>(index + 1) / static_cast<float>(layerCount);
            const auto layerProgress = [&progress, begin, end](float value)
            {
                if (progress)
                {
                    progress(MapProgress(begin, end, value));
                }
            };
            const auto& source = snapshot.layers[index];
            if (!source)
            {
                result.layers.push_back(nullptr);
                report(end);
                continue;
            }
            auto output = std::make_shared<paint::BitmapLayer>();
            bool ok = false;
            switch (snapshot.transform)
            {
            case DocumentTransform::Resample:
                ok = paint::ResampleLayer(*source, snapshot.width, snapshot.height, *output,
                                          token, layerProgress);
                break;
            case DocumentTransform::Canvas:
                ok = paint::ResizeCanvasLayer(*source, snapshot.width, snapshot.height,
                                              snapshot.anchor, *output, token, layerProgress);
                break;
            case DocumentTransform::Crop:
                ok = paint::CropLayer(*source, snapshot.cropLeft, snapshot.cropTop,
                                      snapshot.width, snapshot.height, *output, token,
                                      layerProgress);
                break;
            case DocumentTransform::RotateClockwise:
                ok = paint::RotateLayer90(*source, true, *output, token, layerProgress);
                break;
            case DocumentTransform::RotateCounterClockwise:
                ok = paint::RotateLayer90(*source, false, *output, token, layerProgress);
                break;
            case DocumentTransform::Rotate180:
                ok = paint::RotateLayer180(*source, *output, token, layerProgress);
                break;
            case DocumentTransform::FlipHorizontal:
                ok = paint::FlipLayerHorizontal(*source, *output, token, layerProgress);
                break;
            case DocumentTransform::FlipVertical:
                ok = paint::FlipLayerVertical(*source, *output, token, layerProgress);
                break;
            }
            if (!ok)
            {
                result.layers.clear();
                result.error = L"图像变换计算失败";
                return false;
            }
            result.layers.push_back(std::move(output));
            report(end);
        }
        report(1.0f);
        return true;
    }
    catch (const std::bad_alloc&)
    {
        result.layers.clear();
        result.error = L"图像变换所需内存不足";
        return false;
    }
}

bool CommitDocumentTransform(Document& document, const DocumentTransformResult& result)
{
    if (result.layers.size() != document.Layers().size() || result.width <= 0 ||
        result.height <= 0)
    {
        return false;
    }
    for (size_t i = 0; i < result.layers.size(); ++i)
    {
        LayerItem& layer = document.Layers()[i];
        layer.pixels = result.layers[i];
        layer.text.reset();
        layer.shapes.clear();
        layer.kind = LayerKind::Raster;
    }
    document.SetSize(result.width, result.height);
    return true;
}

} // namespace app
