#pragma once

#include "app/Document.h"
#include "app/DocumentTransform.h"
#include "core/TaskSystem.h"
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

    struct LayerFilterSnapshot
    {
        uint32_t layerId = 0;
        paint::FilterSettings settings;
        std::shared_ptr<paint::BitmapLayer> source;
        std::shared_ptr<paint::SelectionMask> selection;
    };

    struct LayerFilterResult
    {
        std::vector<uint8_t> before;
        std::vector<uint8_t> after;
        std::wstring error;
        // 历史面板里的操作名：描边与普通滤镜区分开。
        std::wstring historyLabel;
    };

    bool CaptureLayerFilter(const Document& document,
                            const std::shared_ptr<paint::SelectionMask>& selection,
                            const paint::FilterSettings& settings, LayerFilterSnapshot& snapshot,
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
