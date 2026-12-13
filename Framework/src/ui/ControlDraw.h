#pragma once

#include "gfx/Types.h"
#include "ui/ScrollView.h"
#include "ui/Toolbar.h"

#include <string_view>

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

// ---- 内部绘制助手 ----
// 供控件与面板共用的纯绘制原语：几何由调用方按 LayoutMetrics 算好，
// 这些函数只负责外观，不持有状态也不参与命中。公开的控件接口在 Control.h，
// 这里只服务于实现文件的绘制细节。

// 滑块行：左侧标题，右侧当前值；整行可拖动。
void DrawSlider(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const gfx::Rect& row,
                std::wstring_view label, std::wstring_view value, float position, bool hovered,
                bool active, float scale, const Theme& theme, bool enabled = true);

// 下拉选择行：左侧标题，右侧当前值与展开箭头；整行可点击。
void DrawComboBox(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const gfx::Rect& row,
                  std::wstring_view label, std::wstring_view value, bool hovered,
                  bool pressed, bool open, bool focused, float scale, const Theme& theme);

void DrawCheckbox(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const gfx::Rect& row,
                  std::wstring_view label, bool checked, bool hovered, bool focused,
                  float scale, const Theme& theme, bool enabled = true);

// 分节标题：整行可点击，右侧用加号/减号表示折叠状态。
void DrawSectionHeader(gfx::IRenderer& renderer, gfx::ITextRenderer& text,
                       const gfx::Rect& bounds, std::wstring_view title, bool expanded,
                       bool hovered, bool pressed, bool focused, float scale,
                       const Theme& theme);

// 透明色预览用的棋盘格底纹。
void DrawCheckerboard(gfx::IRenderer& renderer, const gfx::Rect& bounds, float cellSize);

// 焦点环：在控件外侧描一圈，保证键盘焦点可见。
void DrawFocusRing(gfx::IRenderer& renderer, const gfx::Rect& bounds, float radius, float scale,
                   const Theme& theme);

// 颜色行：左侧标题，右侧色块；色块下方显示透明度。
void DrawColorSwatch(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const gfx::Rect& row,
                     std::wstring_view label, const gfx::Color& color, bool hovered,
                     bool focused, float scale, const Theme& theme);

// 纯色格：棋盘格底 + 颜色填充；selected 用强调色描边标出当前取色槽位。
void DrawColorChip(gfx::IRenderer& renderer, const gfx::Rect& bounds, const gfx::Color& color,
                   bool hovered, bool selected, bool focused, float scale, const Theme& theme);

// 前景/背景交换按钮：两枚相对的箭头，矢量绘制，不依赖字体字形。
void DrawColorSwapButton(gfx::IRenderer& renderer, const gfx::Rect& bounds, bool hovered,
                         bool pressed, bool focused, float scale, const Theme& theme);

void DrawScrollbar(gfx::IRenderer& renderer, const ScrollView& scroll, bool hovered,
                   bool dragging, const Theme& theme);

// 单行文本输入框：带选区与光标，clip 用于把绘制限制在滚动视口内。
void DrawTextField(gfx::IRenderer& renderer, gfx::ITextRenderer& text, TextField& field,
                   const gfx::Rect& bounds, float scale, bool focused, bool caretVisible,
                   const Theme& theme, const gfx::Rect* clip = nullptr);

// 按当前几何实时计算输入法锚点；不依赖控件是否已经绘制过。
gfx::Rect TextFieldCaretBounds(gfx::ITextRenderer& text, const TextField& field,
                               const gfx::Rect& bounds, float scale, const Theme& theme);

// 工具栏图标：只用矩形与圆角描边拼出，bounds 为方形图标区。
void DrawToolbarIcon(gfx::IRenderer& renderer, gfx::ITextRenderer& text,
                     const gfx::Rect& bounds, ToolbarIcon icon, float scale,
                     const gfx::Color& color);

} // namespace ui
