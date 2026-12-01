#pragma once

#include <cstdint>
#include <vector>

namespace ui
{

// 通用多选模型：按 id 记录选中项，与行序无关，重排或重建行模型后仍然有效。
// Shift 连选需要当前显示顺序，由调用方随操作一起传入。
class SelectionModel final
{
public:
    enum class Mode
    {
        Replace,
        Toggle,
        Range,
    };

    bool IsSelected(uint32_t id) const;
    bool Empty() const noexcept { return m_ids.empty(); }
    int Count() const noexcept { return static_cast<int>(m_ids.size()); }
    const std::vector<uint32_t>& Ids() const noexcept { return m_ids; }
    // 最近一次操作命中的项，调用方可据此同步"当前项"。
    uint32_t Active() const noexcept { return m_active; }
    // Shift 连选的起点。
    uint32_t Anchor() const noexcept { return m_anchor; }

    // order 是当前可显示的 id 顺序（只用于 Range）；不在其中时按单选处理。
    void Select(uint32_t id, Mode mode, const std::vector<uint32_t>& order);
    // 剔除已经删除或隐藏的 id；当前项随之修正。
    void Prune(const std::vector<uint32_t>& order);
    void Clear();
    // 整份替换，不做连选推算：供撤销快照这类"原样还原"的场景使用。
    void SetState(std::vector<uint32_t> ids, uint32_t anchor, uint32_t active);

private:
    std::vector<uint32_t> m_ids;
    uint32_t m_anchor = 0;
    uint32_t m_active = 0;
};

} // namespace ui
