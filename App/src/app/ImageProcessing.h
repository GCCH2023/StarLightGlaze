#pragma once

#include "app/Document.h"
#include "app/DocumentTransform.h"
#include "core/TaskSystem.h"
#include "paint/ImageCodec.h"
#include "paint/ImageFilter.h"
#include "paint/SelectionMask.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace app
{

    struct DocumentTaskStamp
    {
        uint64_t generation = 0;
        uint64_t contentRevision = 0;
        int width = 0;
        int height = 0;
        uint32_t activeLayerId = 0;
        std::vector<LayerItem> layers;
        std::vector<uint32_t> pixelRevisions;
        std::shared_ptr<paint::SelectionMask> selection;
    };

    void CaptureDocumentTaskStamp(const Document& document, uint64_t generation,
                                  uint64_t contentRevision,
                                  const std::shared_ptr<paint::SelectionMask>& selection,
                                  DocumentTaskStamp& stamp);
    bool IsDocumentTaskStampCurrent(const Document& document, uint64_t generation,
                                    uint64_t contentRevision,
                                    const std::shared_ptr<paint::SelectionMask>& selection,
                                    const DocumentTaskStamp& stamp);

    // 滤镜作用范围：当前图层，或以整幅可见图像为输入、把描边写回当前图层。
    enum class FilterScope
    {
        ActiveLayer = 0,
        ImageOutline,
    };

    struct LayerFilterSnapshot
    {
        uint32_t layerId = 0;
        paint::FilterSettings settings;
        // 滤镜输入：普通滤镜是当前图层，图像描边是所有可见图层的合成结果。
        std::shared_ptr<paint::BitmapLayer> source;
        // 真正要被写回并用于撤销的当前图层内容。
        std::shared_ptr<paint::BitmapLayer> before;
        std::shared_ptr<paint::SelectionMask> selection;
    };

    struct LayerFilterResult
    {
        std::vector<uint8_t> before;
        std::vector<uint8_t> after;
        std::wstring error;
        // 历史面板里的操作名：描边与普通滤镜区分开。
        std::wstring historyLabel;
        // 图像描边写进隐藏图层时，提交后把目标层显示出来，否则结果不可见。
        bool revealLayer = false;
    };

    bool CaptureLayerFilter(const Document& document,
                            const std::shared_ptr<paint::SelectionMask>& selection,
                            const paint::FilterSettings& settings, FilterScope scope,
                            const paint::ImageData* composite, LayerFilterSnapshot& snapshot,
                            std::wstring& error);
    bool ComputeLayerFilter(const LayerFilterSnapshot& snapshot,
                            const core::CancellationToken& token, LayerFilterResult& result,
                            const core::TaskProgressCallback& progress = {});

    struct DocumentTransformSnapshot
    {
        int width = 0;
        int height = 0;
        DocumentTransform transform = DocumentTransform::Resample;
        paint::CanvasAnchor anchor = paint::CanvasAnchor::TopLeft;
        // Crop 的左上角；其它变换忽略。
        int cropLeft = 0;
        int cropTop = 0;
        std::vector<std::shared_ptr<paint::BitmapLayer>> layers;
    };

    struct DocumentTransformResult
    {
        int width = 0;
        int height = 0;
        std::vector<std::shared_ptr<paint::BitmapLayer>> layers;
        std::wstring error;
    };

    bool CaptureDocumentTransform(const Document& document, int width, int height,
                                  DocumentTransform transform, paint::CanvasAnchor anchor,
                                  DocumentTransformSnapshot& snapshot, std::wstring& error,
                                  int cropLeft = 0, int cropTop = 0);
    bool ComputeDocumentTransform(const DocumentTransformSnapshot& snapshot,
                                  const core::CancellationToken& token,
                                  DocumentTransformResult& result,
                                  const core::TaskProgressCallback& progress = {});
    bool CommitDocumentTransform(Document& document, const DocumentTransformResult& result);

} // namespace app
