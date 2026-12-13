#pragma once

#include "gfx/Types.h"
#include "ui/Menu.h"
#include "ui/TextInputTarget.h"
#include "ui/Widget.h"

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gfx
{
class IRenderer;
class ITextRenderer;
class TextRenderer;
class UiRenderer;
}

namespace ui
{

struct Theme;
class TextField;

struct DialogButton
{
    std::wstring label;
    int command = 0;
    bool primary = false;
};

// 表单行，三种形态按成员推断：
//   edit 非空      → 输入框（numeric 决定是否只收数字）
//   choices 非空   → 选择行，选中项写回 *choiceIndex
//   其余           → 只读信息行，原样显示 value
// trailingChoices 非空时，行尾再放一个窄下拉（如宽度后面的单位）。
struct DialogField
{
    std::wstring label;
    TextField* edit = nullptr;
    bool numeric = false;
    std::wstring value;
    std::vector<std::wstring> choices;
    int* choiceIndex = nullptr;
    std::vector<std::wstring> trailingChoices;
    int* trailingChoiceIndex = nullptr;
    // 行尾窄下拉的宽度（DIP）；0 表示按默认值。
    float trailingWidth = 0.0f;
    // 行尾留白但不放控件（如背景色预览块），单位 DIP。
    float trailingReserve = 0.0f;
    // 行尾颜色预览块，占用 trailingReserve 留出的位置；alpha < 1 时垫棋盘格。
    bool trailingSwatch = false;
    gfx::Color swatchColor{ 1.0f, 1.0f, 1.0f, 1.0f };
    bool swatchActive = false;
    // numeric 时是否接受开头的负号（亮度、色相这类跨零参数）。放在末尾：
    // 现有表单都用位置初始化，插在中间会让所有 `{ 标签, 编辑框, numeric, ... }`
    // 静默错位到 value 上。
    bool allowSign = false;
    // 复选框行：checked 非空时整行可点，点击直接取反。
    bool* checked = nullptr;
    // 滑块行：edit 非空且 slider 为真时，输入框左侧再画一条滑块，
    // 两者共用同一个 TextField，量程为 [sliderMin, sliderMax]。
    bool slider = false;
    int sliderMin = 0;
    int sliderMax = 100;
    // 操作按钮行：非零时在控件区画一个按钮，点击触发该命令；
    // 按钮文字放在 value 里，label 留空。
    int actionCommand = 0;

    bool IsChoice() const noexcept { return edit == nullptr && !choices.empty(); }
    bool IsInfo() const noexcept { return edit == nullptr && choices.empty(); }
    bool IsCheckbox() const noexcept { return checked != nullptr; }
    bool IsSlider() const noexcept { return slider && edit != nullptr; }
    bool IsAction() const noexcept { return actionCommand != 0; }
    bool HasTrailing() const noexcept
    {
        return !trailingChoices.empty() || trailingReserve > 0.0f;
    }
};

// 分页表单：每页一套字段，页签排在正文与表单之间。只有一页时不显示页签。
struct DialogPage
{
    std::wstring label;
    std::vector<DialogField> fields;
};

struct DialogCallbacks
{    std::function<void(int previous, int current)> fieldFocused;
    std::function<void()> fieldEdited;
    std::function<void(int row, bool trailing, int item)> choiceSelected;
    std::function<void(int row, float x, float y, bool shift)> textSelectionRequested;
    std::function<void(int row)> swatchRequested;
    std::function<void(int command)> command;
    std::function<void()> cancel;
    std::function<void(bool captured)> captureChanged;
    std::function<void()> invalidate;
};

// 模态对话框：半透明遮罩、标题、正文、表单与底部按钮。几何在 Open / Relayout 时算好，
// 绘制与命中测试共用。
class Dialog : public Widget, public TextInputTarget
{
public:
    void Configure(DialogCallbacks callbacks) { m_callbacks = std::move(callbacks); }

    void Open(std::wstring title, std::vector<std::wstring> lines,
              std::vector<DialogButton> buttons, float scale, const Theme& theme,
              gfx::ITextRenderer& text, const gfx::Rect& windowBounds,
              std::vector<DialogField> fields = {});
    // 分页表单：页签可点击，切换页只换字段，不改变标题与按钮。
    // activePage 为打开时停在的页，越界会被夹到合法范围。
    void Open(std::wstring title, std::vector<std::wstring> lines,
              std::vector<DialogButton> buttons, float scale, const Theme& theme,
              gfx::ITextRenderer& text, const gfx::Rect& windowBounds,
              std::vector<DialogPage> pages, int activePage = 0);

    void SetCaretVisible(bool visible) noexcept { m_caretVisible = visible; }
    void Draw(const WidgetDrawContext& context) const override;
    CursorKind CursorAt(float x, float y) const override;

    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput& in) override;
    void OnPointerCancel() override { CancelPointer(); }
    bool OnKey(const KeyInput& in) override;
    bool OnChar(wchar_t ch) override;
    bool IsInputActive() const noexcept override;
    TextField* InputField() noexcept override;
    const TextField* InputField() const noexcept override;
    gfx::Rect InputBounds() const noexcept override;
    gfx::Rect InputCaretBounds() const override;
    bool BeginComposition() override;
    bool UpdateComposition(std::wstring_view composition) override;
    bool CommitComposition(std::wstring_view text) override;
    void ClearComposition() override;
    void OnTextChanged() override;
    void PointerLeave();
    void CancelPointer() noexcept;

    void Close();

    // 窗口尺寸或 DPI 变化后重算几何：标题、正文、字段指针与编辑内容、焦点状态全部不变。
    void Relayout(float scale, const Theme& theme, gfx::ITextRenderer& text,
                  const gfx::Rect& windowBounds);

    // 字段焦点由控件维护；回调负责宿主里的输入法、表单归一化与光标计时。
    void FocusField(int index);
    int FocusedField() const noexcept { return m_focusedField; }
    int FocusedButton() const noexcept { return m_focusedButton; }
    int HoveredButton() const noexcept { return m_hoveredButton; }
    int PressedButton() const noexcept { return m_pressedButton; }
    int ChoiceHovered() const noexcept { return m_choiceHover; }
    int ChoicePressed() const noexcept { return m_choicePressed; }
    bool HasPointerCapture() const noexcept { return m_pointerCaptured; }
    ui::TextField* FocusedEdit();
    const ui::TextField* FocusedEdit() const;

    // 返回命中的按钮下标；遮罩与面板空白返回 -1。
    int HitTestButton(float x, float y) const;
    bool ButtonBounds(size_t index, gfx::Rect* outBounds) const;

    // 返回命中的表单行下标；空白处返回 -1。选择行整行可点。
    int HitTestField(float x, float y) const;
    bool FieldBounds(size_t index, gfx::Rect* outBounds) const;
    // 行尾窄下拉/预览块的矩形。
    bool FieldTrailingBounds(size_t index, gfx::Rect* outBounds) const;

    // 信息行文本随时可改，不影响几何（值列宽度固定）。
    void SetFieldValue(size_t index, std::wstring value);
    // 行尾颜色预览块：首次调用时启用，之后每次更新颜色与激活态。
    void SetFieldSwatch(size_t index, gfx::Color color, bool active);

    // ---- 选择行弹层 ----
    bool OpenChoice(size_t row, bool trailing);
    void CloseChoice();
    bool IsChoiceOpen() const noexcept { return m_openChoiceRow >= 0; }
    int OpenChoiceRow() const noexcept { return m_openChoiceRow; }
    bool OpenChoiceIsTrailing() const noexcept { return m_openChoiceTrailing; }
    // 弹层条目的命中；未命中返回 -1。
    int HitTestChoiceItem(float x, float y) const;
    bool ChoiceItemBounds(int index, gfx::Rect* outBounds) const;
    bool ChoicePopupContains(float x, float y) const;
    int ChoiceCount() const noexcept;

    bool IsOpen() const noexcept { return !m_buttons.empty(); }
    // 当前分页下标；单页表单恒为 0。
    int ActivePage() const noexcept { return m_activePage; }
    const std::vector<DialogButton>& Buttons() const noexcept { return m_buttons; }
    const std::vector<DialogField>& Fields() const noexcept { return m_fields; }
    // 主按钮下标，没有主按钮时返回 -1。
    int PrimaryIndex() const noexcept;

private:
    // Open 与 Relayout 共用的几何计算；不修改标题、正文、按钮、字段等数据成员。
    void ComputeGeometry(float scale, const Theme& theme, gfx::ITextRenderer& text,
                         const gfx::Rect& windowBounds);
    // 选择弹层锚定到某一行控件，几何随 Relayout 重算。
    void LayoutChoicePopup(const Theme& theme, gfx::ITextRenderer& text,
                           const gfx::Rect& windowBounds);
    void DrawChoiceField(gfx::IRenderer& renderer, gfx::ITextRenderer& text, size_t row,
                         bool trailing, const Theme& theme) const;
    void DrawSwatch(gfx::IRenderer& renderer, size_t row, const Theme& theme) const;
    // 滑块行：从输入框文本解析当前值并画轨道与滑块。
    void DrawSliderField(gfx::IRenderer& renderer, size_t row, const Theme& theme) const;
    // 操作按钮行：在控件区画按钮，点击通过 command 回调触发。
    void DrawActionField(gfx::IRenderer& renderer, gfx::ITextRenderer& text, size_t row,
                         const Theme& theme) const;
    int SliderValue(const DialogField& field) const;
    // 按横坐标更新滑块对应的数值，并同步写回输入框。
    void UpdateSliderFromX(size_t row, float x);
    // 命中操作按钮行；未命中返回 -1。
    int HitTestActionRow(float x, float y) const;
    // 切换分页：换字段、清焦点并重算几何。
    void SetPage(int index);

    void ResetChoice() noexcept;
    void ResetInteraction() noexcept;
    void SetPointerCapture(bool captured);
    void RequestInvalidate() const;
    void FocusButton(int index);
    void CycleFocus(int direction);
    void MoveChoiceHover(int direction);

    gfx::Rect m_titleRow;
    std::wstring m_title;
    std::vector<std::wstring> m_lines;
    std::vector<gfx::Rect> m_lineBounds;
    std::vector<DialogButton> m_buttons;
    std::vector<gfx::Rect> m_buttonBounds;
    std::vector<DialogField> m_fields;
    // 分页表单的完整内容；单页时只有一个元素且不画页签。
    std::vector<DialogPage> m_pages;
    int m_activePage = 0;
    std::vector<gfx::Rect> m_pageBounds;
    std::vector<gfx::Rect> m_fieldLabelBounds;
    std::vector<gfx::Rect> m_fieldBounds;
    // 滑块行的轨道区域；其余行留空。
    std::vector<gfx::Rect> m_fieldSliderBounds;
    std::vector<gfx::Rect> m_fieldTrailingBounds;
    float m_scale = 1.0f;
    gfx::Rect m_windowBounds;
    const Theme* m_theme = nullptr;
    gfx::ITextRenderer* m_text = nullptr;
    DialogCallbacks m_callbacks;

    int m_hoveredButton = -1;
    int m_pressedButton = -1;
    int m_focusedField = -1;
    int m_focusedButton = -1;
    int m_choiceHover = -1;
    int m_choicePressed = -1;
    bool m_pointerCaptured = false;
    bool m_caretVisible = false;

    int m_openChoiceRow = -1;
    bool m_openChoiceTrailing = false;
    // 正在拖动的滑块行；-1 表示没有。
    int m_draggingSliderRow = -1;
    // 操作按钮行的悬停与按下状态。
    int m_hoveredActionRow = -1;
    int m_pressedActionRow = -1;
    MenuPopup m_choicePopup;
};

} // namespace ui
