#pragma once

#include "app/Document.h"
#include "paint/SelectionMask.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace app
{

    // 文档快照：只描述"文档是什么"，不描述"界面长什么样"。
    // 图层、当前层、尺寸、选区都是小对象，整份保存比逐条命令实现简单可靠。
    // 布局树（面板显隐/停靠/分隔条）刻意不在其中——面板怎么摆不影响文档内容，
    // 让 Ctrl+Z 去撤销一次面板拖拽只会让用户困惑。
    struct EditorSnapshot
    {
        // 图层多选的纯数据形态：id 与连选锚点/当前项。ui::SelectionModel 是控件层
        // 类型，快照里只留数据，恢复时再灌回模型（见 SelectionModel::SetState）。
        struct LayerSelection
        {
            std::vector<uint32_t> ids;
            uint32_t anchor = 0;
            uint32_t active = 0;
        };

        std::vector<app::LayerItem> layers;
        int activeLayer = 0;
        LayerSelection layerSelection;
        uint32_t nextLayerNumber = 1;
        // 文档尺寸与图层位图指针一起进快照：改画布不留下像素补丁，
        // 整层替换（翻转、旋转 180°）也可能结构与内容都对不上旧状态。
        int documentWidth = 0;
        int documentHeight = 0;
        // 背景色随文档保存，也随撤销回退；它不是像素，单独记一份。
        gfx::Color background{ 1.0f, 1.0f, 1.0f, 1.0f };
        // 选区与图层一样按指针进快照：每次选区操作都换新掩码，撤销就是换回旧对象。
        std::shared_ptr<paint::SelectionMask> selection;
    };

    // 一次笔画在某一层上留下的像素改动，按包围盒存改动前后两份。
    // 结构快照共享同一块像素，无法承担"内容"的撤销，所以像素单独记账。
    struct PixelPatch
    {
        uint32_t layerId = 0;
        int left = 0;
        int top = 0;
        int right = 0;
        int bottom = 0;
        std::vector<uint8_t> before;
        std::vector<uint8_t> after;

        size_t Bytes() const noexcept { return before.size() + after.size(); }
    };

    // 撤销/重做栈：只管"有哪些步、现在停在哪一步、超出预算丢掉哪一端"，不碰文档。
    // 快照怎么抓、怎么还原、像素怎么贴都由宿主经回调提供，
    // 这样历史策略与文档/界面实现互不相识。
    class HistoryController
    {
    public:
        // 一步历史：从上一状态来到本状态的完整描述。
        struct Step
        {
            EditorSnapshot snapshot;
            // 空表示这一步只动了结构；撤销时贴 before，重做时贴 after。
            std::vector<PixelPatch> patches;
            // 行身份与展示文本：序号在会话内单调递增，最旧的一步被裁掉后
            // 其余行仍然指向同一步；标签供历史面板直接显示。
            uint32_t serial = 0;
            std::wstring label;
        };

        // 宿主能力：抓当前状态、还原某个状态、按方向贴像素。
        using CaptureFn = std::function<EditorSnapshot()>;
        using RestoreFn = std::function<void(const EditorSnapshot&)>;
        using PatchFn = std::function<void(const std::vector<PixelPatch>& patches, bool redo)>;

        // 序号范围：历史行 id 的高段留了约 52 万步的余量。
        static constexpr uint32_t kSerialMax = 0x7FFF0;
        static constexpr size_t kLimit = 100;
        // 像素补丁的总字节预算：一笔覆盖全幅的大笔画约 2×画布字节，
        // 一百笔能压满内存，所以另按字节数裁剪，只保留最近的若干步。
        static constexpr size_t kPixelBudget = 128u * 1024u * 1024u;

        void SetHandlers(CaptureFn capture, RestoreFn restore, PatchFn applyPatches);

        // 以当前状态作为历史起点（启动、重置）。
        void Reset();
        // 改动成功后压入新状态；与当前状态相同且无像素补丁则忽略，并丢弃重做分支。
        // 带像素补丁时，即使结构没变（一笔画完）也照样记一步。
        void Record(std::wstring label);
        void Record(std::vector<PixelPatch> patches, std::wstring label);

        bool CanUndo() const;
        bool CanRedo() const;
        bool Undo();
        bool Redo();

        // 只读查询：面板与冒烟用例按步取展示数据。
        size_t Size() const noexcept { return m_steps.size(); }
        bool Empty() const noexcept { return m_steps.empty(); }
        size_t Index() const noexcept { return m_index; }
        uint32_t SerialAt(size_t index) const { return m_steps[index].serial; }
        const std::wstring& LabelAt(size_t index) const { return m_steps[index].label; }
        const std::wstring& LastLabel() const { return m_steps.back().label; }

    private:
        static bool SameSnapshot(const EditorSnapshot& a, const EditorSnapshot& b);
        uint32_t NextSerial();
        size_t PixelBytes() const;

        std::vector<Step> m_steps;
        size_t m_index = 0;
        uint32_t m_serial = 1;
        CaptureFn m_capture;
        RestoreFn m_restore;
        PatchFn m_applyPatches;
    };

} // namespace app
