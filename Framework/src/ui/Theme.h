#pragma once

#include "gfx/TextRenderer.h"
#include "gfx/Types.h"

namespace ui
{

// 主题身份：只用于设置项、日志与冒烟断言。绘制代码不按 kind 分支，
// 一律读 token，这样新增主题不需要在绘制路径里加 if。
enum class ThemeKind
{
    Dark,
    Light
};

// 主题的视觉 token。尺寸单位为 DIP，布局与绘制时按 DPI 缩放。
// 默认值是深色主题；MakeLightTheme 会覆盖全部颜色，只保留字体与尺寸。
struct Theme
{
    ThemeKind kind = ThemeKind::Dark;
    gfx::Color windowBackground{ 0.067f, 0.071f, 0.082f, 1.0f };
    gfx::Color panelBackground{ 0.106f, 0.114f, 0.129f, 1.0f };
    gfx::Color panelRaised{ 0.137f, 0.149f, 0.169f, 1.0f };
    gfx::Color headerBackground{ 0.078f, 0.082f, 0.094f, 1.0f };
    gfx::Color canvasBackground{ 0.043f, 0.047f, 0.055f, 1.0f };
    gfx::Color paper{ 0.925f, 0.914f, 0.886f, 1.0f };
    gfx::Color border{ 0.169f, 0.184f, 0.208f, 1.0f };
    gfx::Color textPrimary{ 0.902f, 0.918f, 0.949f, 1.0f };
    gfx::Color textSecondary{ 0.580f, 0.631f, 0.710f, 1.0f };
    gfx::Color accent{ 0.251f, 0.549f, 1.000f, 1.0f };
    gfx::Color accentSoft{ 0.251f, 0.549f, 1.000f, 0.180f };
    // 文本选择底色：比面板高亮更实，深色背景上要能一眼看清选区范围。
    gfx::Color textSelection{ 0.251f, 0.549f, 1.000f, 0.450f };
    gfx::Color controlHover{ 0.180f, 0.196f, 0.224f, 1.0f };
    gfx::Color controlPressed{ 0.251f, 0.549f, 1.000f, 0.320f };
    gfx::Color focusRing{ 0.400f, 0.647f, 1.000f, 1.0f };
    // 焦点边框总开关：默认关闭。绘制路径全部保留，仅在此标志打开时才画焦点环；
    // 放在主题里便于日后统一切换，且不影响布局与文本测量。
    bool showFocusRing = false;
    gfx::Color menuBackground{ 0.098f, 0.106f, 0.122f, 1.0f };
    gfx::Color track{ 0.196f, 0.212f, 0.243f, 1.0f };
    gfx::Color thumb{ 0.760f, 0.800f, 0.870f, 1.0f };
    // 强调色的悬停/按下态与主按钮前景：由主题直接给出，
    // 绘制端不再对 accent 做通道加减，浅色主题才能独立决定明暗方向。
    gfx::Color accentHover{ 0.331f, 0.629f, 1.0f, 1.0f };
    gfx::Color accentPressed{ 0.196f, 0.428f, 0.780f, 1.0f };
    gfx::Color onAccent{ 1.0f, 1.0f, 1.0f, 1.0f };
    // 错误/危险文本。
    gfx::Color danger{ 0.945f, 0.443f, 0.412f, 1.0f };
    // 画布网格线。
    gfx::Color gridLine{ 0.30f, 0.31f, 0.33f, 0.22f };
    // 浮层投影与滚动条底槽：浅色主题需要更轻的阴影，不能沿用黑色高透明度。
    gfx::Color shadow{ 0.0f, 0.0f, 0.0f, 0.35f };
    gfx::Color scrollTrack{ 0.0f, 0.0f, 0.0f, 0.22f };
    // 浮动卡片（导航器）：旧实现是半透明深色，单独给 token，避免浅色主题留一块黑。
    gfx::Color floatingPanel{ 0.10f, 0.11f, 0.13f, 0.90f };
    gfx::Color floatingShadow{ 0.0f, 0.0f, 0.0f, 0.28f };

    float cornerRadius = 6.0f;
    float panelRadius = 8.0f;
    float padding = 12.0f;
    // 滚动条尺寸（DIP）：轨道贴内容区右侧，间距留在内容与轨道之间，
    // 最小拇指长度保证内容很长时拇指仍可抓取。
    float scrollbarWidth = 8.0f;
    float scrollbarGap = 6.0f;
    float scrollbarMinThumb = 28.0f;

    gfx::TextStyle titleStyle;
    gfx::TextStyle bodyStyle;
    gfx::TextStyle captionStyle;
    // 等宽样式：地址、字节、反汇编一类需要上下对齐的列。与正文同字号，
    // 这样多列混排时基线一致，不会一行高一行低。
    gfx::TextStyle monoStyle;
    gfx::TextStyle monoCaptionStyle;
};

Theme MakeDarkTheme();
Theme MakeLightTheme();

} // namespace ui
