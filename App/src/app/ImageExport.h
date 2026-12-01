#pragma once

#include "app/Document.h"
#include "core/TaskSystem.h"
#include "paint/Blend.h"
#include "paint/ImageCodec.h"

#include <cstdint>
#include <string>
#include <vector>

namespace app
{

    struct ImageExportLayer
    {
        std::vector<uint8_t> pixels;
        paint::BlendMode blend = paint::BlendMode::Normal;
        float opacity = 1.0f;
    };

    struct ImageExportSnapshot
    {
        int width = 0;
        int height = 0;
        paint::Rgba background;
        std::wstring path;
        std::wstring codecId;
        // 列表末尾在最底层，与画布叠放顺序一致。
        std::vector<ImageExportLayer> layers;
    };

    bool CaptureImageExport(const Document& document, const std::wstring& path,
                            const paint::ImageCodec& codec, ImageExportSnapshot& snapshot,
                            std::wstring& error);
    bool WriteImageExport(const ImageExportSnapshot& snapshot,
                          const core::CancellationToken& token, std::wstring& error);

} // namespace app
