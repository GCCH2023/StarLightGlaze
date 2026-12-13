#pragma once

#include "ui/TextField.h"

#include <string>
#include <string_view>

namespace ui
{

// 单行输入框的编辑键约定。
//
// `TextField` 只是文本与光标的**模型**：它知道怎么插入、删除、撤销，但不知道
// 用户按了哪个键，也不知道剪贴板在哪。键到模型的映射放在这里，原因是它会被
// 每一个用到输入框的窗口各写一遍——实测同一份映射在一个项目里就出现了三份，
// 各自漂移（某一处的 Ctrl+X 只复制不删、某一处粘贴不过滤数字）。契约只有一份时，
// "输入框该有的行为"才有一致的答案。
//
// 这里**不**决定键从哪来、什么时候该送到输入框：那属于窗口的消息路由。

struct TextEditOptions
{
    // Ctrl+C / Ctrl+X / Ctrl+V。关掉时这三个键不认领，交回调用方。
    bool clipboard = true;
    // Ctrl+Z / Ctrl+Shift+Z / Ctrl+Y。关掉时交回调用方——有些窗口里 Ctrl+Z
    // 撤的是文档而不是输入框里的字（比如"按了没用，撤销的是上一步编辑"），
    // 这条策略归窗口，不归控件。
    bool history = true;
    // 只粘贴十进制数字。给纯数字输入框用：从别处复制来的 "12 px" 粘进去
    // 应当得到 12，而不是把字母也塞进数字框。
    bool digitsOnly = false;
    // digitsOnly 时允许开头的负号。跨零参数（亮度 -100..100）用：
    // "-20" 粘进去仍然是 -20，而 "8-9" 只取数字。
    bool allowSign = false;
};

struct TextEditResult
{
    // 这个键属于输入框。调用方不该再把它送给列表、快捷键或菜单。
    bool handled = false;
    // 文本真的变了（不是光标/选区变了）。改了文本的调用方一般要通知过滤、
    // 校验或重排；只动光标的不需要。
    bool changed = false;
    // Ctrl+V 按下了但剪贴板里没有可用文本。区分"没粘贴"与"粘贴了空串"：
    // 静默什么都不发生，用户会以为按键坏了。
    bool pasteFailed = false;
};

// 把一次按键作用到 field 上。返回 handled=false 表示这个键不归输入框管。
TextEditResult HandleTextFieldKey(TextField& field, unsigned key, bool shift, bool control,
                                  const TextEditOptions& options = {});

// 输入框的鼠标选区。
//
// `TextField` 只回答"x 这个位置对应哪个字符边界"，不回答"这一下是单击、双击还是
// 三击"、也不记录 Anchor 该固定在哪。这套判定每个宿主窗口都要用一次，各写一遍就
// 会漂移——实测的形态是"Ctrl+A 能全选、鼠标怎么拖都选不上"，看起来像控件坏了，
// 其实是没有一条把鼠标事件翻译成选区的路径。
//
// 三个入口与窗口消息一一对应：
//   WM_LBUTTONDOWN → Begin(...)，返回 true 就 SetCapture
//   WM_MOUSEMOVE   → Active() 为真时 DragTo(...)
//   WM_LBUTTONUP   → End()，然后 ReleaseCapture
class TextSelection
{
public:
    // 坐标约定与 TextField::PlaceCaretAt 一致：caretX 是**可视区坐标**（已减去
    // 输入框左边与内边距，不含横向滚动量）。clickX/clickY 只用来判定连击，可以是
    // 客户区坐标。nowMs 传 0 取当前计时；自检可以给固定值，让判据不依赖真实时钟。
    bool Begin(TextField& field, float caretX, int clickX, int clickY,
               gfx::ITextRenderer& text, const gfx::TextStyle& style, bool shift,
               unsigned long long nowMs = 0);

    // 连击判定的时窗与落点容差。默认值按常见桌面设定给（500ms、4 像素），
    // 宿主可以拿系统参数覆盖——面板不认识平台，也不该假定用户的节奏。
    void SetDoubleClickWindow(unsigned long long windowMs, int spanX, int spanY) noexcept
    {
        m_windowMs = windowMs;
        m_spanX = spanX;
        m_spanY = spanY;
    }

    // 拖动中：Anchor 保持按下时的位置，只移动活动端。
    // field 必须是 Begin 传的那个；换了输入框返回 false——旧拖选该由调用方 End
    // 掉，这里不替它猜"用户其实想拖新框"。
    bool DragTo(TextField& field, float caretX, gfx::ITextRenderer& text,
                const gfx::TextStyle& style);

    // 抬起、失焦、浮层关闭都走这里。**不清连击计数**：双击的第二下要能接着累计。
    void End() noexcept { m_field = nullptr; }
    bool Active() const noexcept { return m_field != nullptr; }
    // 正在拖的那个输入框。宿主用它判"焦点是不是已经换到别的框了"。
    TextField* BoundField() const noexcept { return m_field; }

private:
    TextField* m_field = nullptr;
    int m_clickCount = 0;
    unsigned long long m_lastClickMs = 0;
    int m_lastClickX = 0;
    int m_lastClickY = 0;
    unsigned long long m_windowMs = 500;
    int m_spanX = 4;
    int m_spanY = 4;
};

// ---- 按命令调用（菜单项、快捷键表用；与按键走同一份实现）----
// 返回值表示"文本变了没有"，供调用方决定是否重画/通知。
bool CopySelection(TextField& field);
bool CutSelection(TextField& field);
bool PasteInto(TextField& field, bool digitsOnly = false, bool allowSign = false);

// ---- 剪贴板 ----
// 读写剪贴板在 ui/Clipboard.h：那是唯一一处直接调用平台能力的地方。

} // namespace ui
