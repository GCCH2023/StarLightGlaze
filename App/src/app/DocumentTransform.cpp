#include "app/DocumentTransform.h"

#include "app/AppMetrics.h"
#include "app/ImageProcessing.h"
#include "core/Log.h"
#include "core/Text.h"

#include <format>
#include <new>

namespace app
{

bool ValidateDocumentSize(int width, int height, std::wstring* reason)
{
    if (width <= 0 || height <= 0 || width > kMaxDocumentExtent ||
        height > kMaxDocumentExtent)
    {
        if (reason != nullptr)
        {
            *reason = std::format(L"尺寸超出范围：单边最大 {} 像素", kMaxDocumentExtent);
        }
        return false;
    }
    if (static_cast<long long>(width) * static_cast<long long>(height) > kMaxDocumentPixels)
    {
        if (reason != nullptr)
        {
            *reason = std::format(L"像素总量过大：上限 {} 百万像素",
                                  kMaxDocumentPixels / 1000000);
        }
        return false;
    }
    return true;
}

bool ApplyDocumentTransform(Document& document, int width, int height,
                            DocumentTransform transform, paint::CanvasAnchor anchor,
                            const TransformCallbacks& callbacks)
{
    if (!ValidateDocumentSize(width, height))
    {
        SLG_LOG_ERROR("document transform rejected: {}x{}", width, height);
        return false;
    }
    if (callbacks.before)
    {
        callbacks.before();
    }

    DocumentTransformSnapshot snapshot;
    DocumentTransformResult result;
    std::wstring error;
    try
    {
        if (!CaptureDocumentTransform(document, width, height, transform, anchor, snapshot, error))
        {
            SLG_LOG_ERROR("document transform capture failed: {}",
                         core::ToUtf8(error));
            return false;
        }
        if (!ComputeDocumentTransform(snapshot, {}, result))
        {
            SLG_LOG_ERROR("document transform failed: {}x{}: {}", width, height,
                         core::ToUtf8(result.error));
            return false;
        }
    }
    catch (const std::bad_alloc&)
    {
        SLG_LOG_ERROR("document transform failed: out of memory");
        return false;
    }

    const int oldWidth = document.Width();
    const int oldHeight = document.Height();
    if (!CommitDocumentTransform(document, result))
    {
        SLG_LOG_ERROR("document transform commit failed: {}x{}", width, height);
        return false;
    }
    if (callbacks.onApplied)
    {
        callbacks.onApplied(oldWidth, oldHeight);
    }
    SLG_LOG_INFO("document transformed: {}x{} -> {}x{}", oldWidth, oldHeight, width, height);
    return true;
}

} // namespace app
