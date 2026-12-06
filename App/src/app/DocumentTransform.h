#pragma once

#include "app/Document.h"
#include "paint/ImageTransform.h"

#include <functional>
#include <string>

namespace app
{

    // 对整份文档执行的一次几何变换。
    enum class DocumentTransform
    {
        Resample,
        Canvas,
        // 按裁剪框截取；框的位置由 CaptureDocumentTransform 的 cropLeft/cropTop 给出。
        Crop,
        RotateClockwise,
        RotateCounterClockwise,
        Rotate180,
        FlipHorizontal,
        FlipVertical,
    };

    // 文档尺寸的统一校验：单边上限与总像素预算。reason 非空时带可显示的原因。
    bool ValidateDocumentSize(int width, int height, std::wstring* reason = nullptr);

    // 变换前后宿主需要参与的收尾。控制器只改图层像素与文档尺寸，
    // 选区、纹理/缩略图缓存、视图适配、历史与界面重建都由宿主完成。
    struct TransformCallbacks
    {
        // 计算新位图之前调用：未提交的文字编辑要先落定。
        std::function<void()> before;
        // 像素与尺寸已经落位后调用，参数是变换前的尺寸。
        std::function<void(int oldWidth, int oldHeight)> onApplied;
    };

    // 所有新位图都算完才落位：任一图层失败则整次放弃，原文档完全不变。
    bool ApplyDocumentTransform(Document& document, int width, int height,
                                DocumentTransform transform, paint::CanvasAnchor anchor,
                                const TransformCallbacks& callbacks);

} // namespace app
