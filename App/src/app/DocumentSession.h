#pragma once

#include "app/Document.h"
#include "app/EditorState.h"
#include "app/HistoryController.h"
#include "paint/CanvasView.h"
#include "paint/SelectionMask.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace app
{

// 所有打开文档的驻留像素预算（2 GiB）。多文档下非活动文档的位图也常驻内存，
// 超过预算后新建/打开一律拒绝，由用户先关闭文件，避免把内存和显存吃光。
inline constexpr std::size_t kDocumentMemoryBudget = 2ull * 1024u * 1024u * 1024u;

struct DocumentSession
{
    Document document;
    EditorState state;
    HistoryController history;
    paint::CanvasView view;

    std::shared_ptr<paint::SelectionMask> selection;
    std::vector<paint::SelectionSpan> selectionOutlineH;
    std::vector<paint::SelectionSpan> selectionOutlineV;
    bool selectionShowOutline = true;
    bool viewInitialized = false;
    bool viewAutoFit = true;

    uint64_t generation = 0;
    uint64_t contentRevision = 0;

    // 像素换出缓存路径：非空表示这份文档的图层位图已经在磁盘上、内存里只剩空层结构，
    // 切回时按图层 id 读回并清空这个字段。层结构、形状与文字参数始终留在内存里。
    std::wstring evictedCachePath;

    void ClearTransientState()
    {
        state.ClearTransientState();
    }
};

} // namespace app
