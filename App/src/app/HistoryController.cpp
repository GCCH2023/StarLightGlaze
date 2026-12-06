#include "app/HistoryController.h"

#include "core/Log.h"

#include <algorithm>
#include <utility>

namespace app
{

void HistoryController::SetHandlers(CaptureFn capture, RestoreFn restore, PatchFn applyPatches)
{
    m_capture = std::move(capture);
    m_restore = std::move(restore);
    m_applyPatches = std::move(applyPatches);
}

uint32_t HistoryController::NextSerial()
{
    const uint32_t serial = m_serial;
    m_serial = serial >= kSerialMax ? 1u : serial + 1u;
    return serial;
}

void HistoryController::Reset()
{
    m_steps.clear();
    m_index = 0;
    m_serial = 1;
    m_steps.push_back(Step{ m_capture ? m_capture() : EditorSnapshot{}, {}, NextSerial(),
                            L"初始状态" });
}

void HistoryController::Record(std::wstring label)
{
    Record({}, std::move(label));
}

void HistoryController::Record(std::vector<PixelPatch> patches, std::wstring label)
{
    EditorSnapshot snapshot = m_capture ? m_capture() : EditorSnapshot{};
    if (m_steps.empty())
    {
        m_steps.push_back(Step{ std::move(snapshot), std::move(patches), NextSerial(),
                                std::move(label) });
        m_index = 0;
        return;
    }
    // 结构没变也不代表什么都没发生：一笔画完，图层表原样不动，像素却变了。
    if (patches.empty() && SameSnapshot(m_steps[m_index].snapshot, snapshot))
    {
        return;
    }

    // 新的改动发生在历史中间：后面的重做分支作废。
    m_steps.resize(m_index + 1);
    m_steps.push_back(Step{ std::move(snapshot), std::move(patches), NextSerial(),
                            std::move(label) });

    // 条数与像素字节双上限：任一项超了就从最旧的一端丢，直到都回到预算内。
    size_t pixelBytes = PixelBytes();
    while (m_steps.size() > 1 &&
           (m_steps.size() > kLimit || pixelBytes > kPixelBudget))
    {
        for (const PixelPatch& patch : m_steps.front().patches)
        {
            pixelBytes -= std::min(pixelBytes, patch.Bytes());
        }
        m_steps.erase(m_steps.begin());
    }
    m_index = m_steps.size() - 1;
}

size_t HistoryController::PixelBytes() const
{
    size_t total = 0;
    for (const Step& step : m_steps)
    {
        for (const PixelPatch& patch : step.patches)
        {
            total += patch.Bytes();
        }
    }
    return total;
}

bool HistoryController::CanUndo() const
{
    return m_index > 0;
}

bool HistoryController::CanRedo() const
{
    return m_index + 1 < m_steps.size();
}

bool HistoryController::Undo()
{
    if (!CanUndo())
    {
        return false;
    }
    --m_index;
    // 先退像素再换结构：补丁按图层 id 定位，与结构还原的先后无关，
    // 但先把内容退回旧状态，画布重建时看到的就是一致的结果。
    if (m_applyPatches)
    {
        m_applyPatches(m_steps[m_index + 1].patches, false);
    }
    if (m_restore)
    {
        m_restore(m_steps[m_index].snapshot);
    }
    SLG_LOG_INFO("undo: step {} of {}", m_index, m_steps.size() - 1);
    return true;
}

bool HistoryController::Redo()
{
    if (!CanRedo())
    {
        return false;
    }
    ++m_index;
    // 重做与撤销相反：先把结构摆好，再把这一步的像素改动贴上去。
    if (m_restore)
    {
        m_restore(m_steps[m_index].snapshot);
    }
    if (m_applyPatches)
    {
        m_applyPatches(m_steps[m_index].patches, true);
    }
    SLG_LOG_INFO("redo: step {} of {}", m_index, m_steps.size() - 1);
    return true;
}

bool HistoryController::SameSnapshot(const EditorSnapshot& a, const EditorSnapshot& b)
{
    if (a.activeLayer != b.activeLayer || a.nextLayerNumber != b.nextLayerNumber ||
        a.layers.size() != b.layers.size() ||
        a.documentWidth != b.documentWidth || a.documentHeight != b.documentHeight ||
        a.background.r != b.background.r || a.background.g != b.background.g ||
        a.background.b != b.background.b || a.background.a != b.background.a)
    {
        return false;
    }
    for (size_t i = 0; i < a.layers.size(); ++i)
    {
        const app::LayerItem& left = a.layers[i];
        const app::LayerItem& right = b.layers[i];
        if (left.id != right.id || left.kind != right.kind || left.group != right.group ||
            left.parent != right.parent || left.expanded != right.expanded ||
            left.visible != right.visible || left.locked != right.locked ||
            left.name != right.name || left.blend != right.blend || left.opacity != right.opacity ||
            left.pixels != right.pixels || left.text != right.text ||
            left.shapes != right.shapes)
        {
            return false;
        }
    }
    const paint::SelectionMask* leftSelection = a.selection.get();
    const paint::SelectionMask* rightSelection = b.selection.get();
    if ((leftSelection == nullptr) != (rightSelection == nullptr))
    {
        return false;
    }
    if (leftSelection != nullptr && leftSelection != rightSelection &&
        !leftSelection->SameAs(*rightSelection))
    {
        return false;
    }
    return true;
}

} // namespace app
