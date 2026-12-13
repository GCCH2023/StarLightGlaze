#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace gfx
{
class ITextRenderer;
class TextRenderer;
struct TextStyle;
}

namespace ui
{

// 单行文本编辑模型：文字、光标、选区与横向滚动量。绘制由 DrawTextField 负责。
class TextField final
{
public:
    void SetText(std::wstring text);
    void Clear();
    const std::wstring& Text() const noexcept { return m_text; }
    int Length() const noexcept { return static_cast<int>(m_text.size()); }

    // 负值表示不限制长度，超出部分在插入时截断。
    void SetMaxLength(int length) noexcept { m_maxLength = length; }
    int MaxLength() const noexcept { return m_maxLength; }

    int Caret() const noexcept { return m_caret; }
    int SelectionStart() const noexcept;
    int SelectionEnd() const noexcept;
    bool HasSelection() const noexcept { return m_caret != m_anchor; }
    std::wstring SelectedText() const;

    void SelectAll();
    void SetSelection(int anchor, int caret);
    void SetCaret(int index, bool extend = false);
    void MoveCaret(int direction, bool extend = false);
    // 按词边界移动/扩展：连续同类字符算一个词，表意文字按单字处理。
    void MoveCaretWord(int direction, bool extend = false);
    // 选中 index 所在的词；index 落在文本末尾时选最后一个词。
    void SelectWordAt(int index);

    bool Insert(wchar_t ch);
    bool Insert(std::wstring_view text);
    bool Backspace();
    bool DeleteForward();
    bool DeleteSelection();

    // ---- 编辑历史 ----
    // 连续的单字符输入/删除合并成一步；粘贴、删除选区以及任何光标移动都会断开合并。
    bool CanUndo() const noexcept { return !m_undo.empty(); }
    bool CanRedo() const noexcept { return !m_redo.empty(); }
    bool Undo();
    bool Redo();
    // 程序化重置内容后调用，避免把上一份文本当成可撤销的编辑。
    void ClearHistory();

    // ---- 输入法组合 ----
    // 组合串只进入预览层，正文在提交时才改写；提交会替换当前选区。
    void BeginComposition();
    void UpdateComposition(std::wstring_view composition);
    bool CommitComposition(std::wstring_view text);
    void ClearComposition();
    bool IsComposing() const noexcept { return m_composing; }
    const std::wstring& Composition() const noexcept { return m_composition; }

    // 最近一次绘制时的光标位置（客户区坐标），供输入法定位候选窗。
    void SetCaretPoint(float x, float y) const noexcept;
    float CaretPointX() const noexcept { return m_caretPointX; }
    float CaretPointY() const noexcept { return m_caretPointY; }

    // 点击位置使用内容坐标（不含滚动量），光标落在最近的字符边界。
    // extend 为真时固定锚点、只移动活动端，用于鼠标拖选与 Shift+点击。
    void PlaceCaretAt(float localX, gfx::ITextRenderer& text, const gfx::TextStyle& style,
                      bool extend = false);

    float ScrollX() const noexcept { return m_scrollX; }
    // caretExtra 为光标右侧额外要露出的宽度：组合串预览用它撑开可视区。
    void EnsureVisible(float innerWidth, gfx::ITextRenderer& text, const gfx::TextStyle& style,
                       float caretExtra = 0.0f) const;

private:
    struct Snapshot
    {
        std::wstring text;
        int caret = 0;
        int anchor = 0;
    };

    enum class CharGroup { Space, Word, Punct, Single };
    CharGroup GroupAt(int index) const noexcept;
    int WordStartBefore(int index) const;
    int WordEndAfter(int index) const;
    int NextWordStart(int index) const;

    int PreviousBoundary(int index) const;
    int NextBoundary(int index) const;
    float CaretOffset(gfx::ITextRenderer& text, const gfx::TextStyle& style) const;

    // 记录改动前的状态；coalesce 为真且正处在连续输入段时不新增条目。
    void PushHistory(bool coalesce);
    void Restore(const Snapshot& snapshot);
    // 删除当前选区但不记历史，供 Insert 与删除键共用。
    bool EraseSelection();

    std::wstring m_text;
    std::wstring m_composition;
    int m_caret = 0;
    int m_anchor = 0;
    int m_maxLength = -1;
    mutable float m_scrollX = 0.0f;
    mutable float m_caretPointX = 0.0f;
    mutable float m_caretPointY = 0.0f;
    bool m_composing = false;
    // 历史条目保存改动前的文本与双端光标；连续输入段用 m_typingRun 标记合并。
    std::vector<Snapshot> m_undo;
    std::vector<Snapshot> m_redo;
    bool m_typingRun = false;
};

} // namespace ui
