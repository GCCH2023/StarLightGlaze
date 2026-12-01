#include "ui/Theme.h"

#include <algorithm>

namespace ui
{
namespace
{

// 字体与字号只在一处定义：深色/浅色主题只换颜色，不换排版，
// 切换主题因此不需要重建布局，也不会让文字测量结果发生漂移。
void ApplyTypography(Theme& theme)
{
    theme.titleStyle.family = L"Microsoft YaHei UI";
    theme.titleStyle.size = 13.0f;
    theme.titleStyle.weight = 600;
    theme.titleStyle.color = theme.textPrimary;

    theme.bodyStyle = theme.titleStyle;
    theme.bodyStyle.weight = 400;

    theme.captionStyle = theme.bodyStyle;
    theme.captionStyle.size = 11.0f;
    theme.captionStyle.color = theme.textSecondary;

    // 系统自带的等宽字体，不打包分发；缺字时由系统字体回退兜底。
    theme.monoStyle = theme.bodyStyle;
    theme.monoStyle.family = L"Consolas";
    theme.monoStyle.size = 12.5f;

    theme.monoCaptionStyle = theme.monoStyle;
    theme.monoCaptionStyle.size = 11.0f;
    theme.monoCaptionStyle.color = theme.textSecondary;
}

} // namespace

Theme MakeDarkTheme()
{
    Theme theme;
    theme.kind = ThemeKind::Dark;

    theme.windowBackground = { 0.067f, 0.071f, 0.082f, 1.0f };
    theme.panelBackground = { 0.106f, 0.114f, 0.129f, 1.0f };
    theme.panelRaised = { 0.137f, 0.149f, 0.169f, 1.0f };
    theme.headerBackground = { 0.078f, 0.082f, 0.094f, 1.0f };
    theme.canvasBackground = { 0.043f, 0.047f, 0.055f, 1.0f };
    theme.paper = { 0.925f, 0.914f, 0.886f, 1.0f };
    theme.border = { 0.169f, 0.184f, 0.208f, 1.0f };
    theme.textPrimary = { 0.902f, 0.918f, 0.949f, 1.0f };
    theme.textSecondary = { 0.580f, 0.631f, 0.710f, 1.0f };
    theme.accent = { 0.251f, 0.549f, 1.000f, 1.0f };
    theme.accentSoft = { 0.251f, 0.549f, 1.000f, 0.180f };
    // 文本选择底色：比面板高亮更实，深色背景上要能一眼看清选区范围。
    theme.textSelection = { 0.251f, 0.549f, 1.000f, 0.450f };
    theme.controlHover = { 0.180f, 0.196f, 0.224f, 1.0f };
    theme.controlPressed = { 0.251f, 0.549f, 1.000f, 0.320f };
    theme.focusRing = { 0.400f, 0.647f, 1.000f, 1.0f };
    theme.menuBackground = { 0.098f, 0.106f, 0.122f, 1.0f };
    theme.track = { 0.196f, 0.212f, 0.243f, 1.0f };
    theme.thumb = { 0.760f, 0.800f, 0.870f, 1.0f };

    // 与旧绘制代码的通道运算保持一致：默认深色主题的输出不变。
    theme.accentHover = { std::min(theme.accent.r + 0.08f, 1.0f),
                          std::min(theme.accent.g + 0.08f, 1.0f),
                          std::min(theme.accent.b + 0.08f, 1.0f), 1.0f };
    theme.accentPressed = { theme.accent.r * 0.78f, theme.accent.g * 0.78f,
                            theme.accent.b * 0.78f, 1.0f };
    theme.onAccent = { 1.0f, 1.0f, 1.0f, 1.0f };
    theme.danger = { 0.945f, 0.443f, 0.412f, 1.0f };
    theme.gridLine = { 0.30f, 0.31f, 0.33f, 0.22f };
    theme.shadow = { 0.0f, 0.0f, 0.0f, 0.35f };
    theme.scrollTrack = { 0.0f, 0.0f, 0.0f, 0.22f };
    theme.floatingPanel = { 0.10f, 0.11f, 0.13f, 0.90f };
    theme.floatingShadow = { 0.0f, 0.0f, 0.0f, 0.28f };

    ApplyTypography(theme);
    return theme;
}

Theme MakeLightTheme()
{
    Theme theme;
    theme.kind = ThemeKind::Light;

    // 浅色不是深色的反相：保留纸张与画布的层次，只把表面整体提亮，
    // 强调色压深到能在白底上承担正文与主按钮前景。
    theme.windowBackground = { 0.902f, 0.910f, 0.922f, 1.0f };
    theme.panelBackground = { 0.965f, 0.969f, 0.976f, 1.0f };
    theme.panelRaised = { 0.925f, 0.933f, 0.945f, 1.0f };
    theme.headerBackground = { 0.878f, 0.890f, 0.906f, 1.0f };
    theme.canvasBackground = { 0.800f, 0.812f, 0.831f, 1.0f };
    theme.paper = { 0.985f, 0.980f, 0.965f, 1.0f };
    theme.border = { 0.741f, 0.765f, 0.796f, 1.0f };
    theme.textPrimary = { 0.098f, 0.110f, 0.129f, 1.0f };
    theme.textSecondary = { 0.329f, 0.361f, 0.408f, 1.0f };
    theme.accent = { 0.102f, 0.388f, 0.820f, 1.0f };
    theme.accentSoft = { 0.102f, 0.388f, 0.820f, 0.140f };
    theme.textSelection = { 0.102f, 0.388f, 0.820f, 0.280f };
    theme.controlHover = { 0.886f, 0.902f, 0.922f, 1.0f };
    theme.controlPressed = { 0.102f, 0.388f, 0.820f, 0.180f };
    theme.focusRing = { 0.055f, 0.310f, 0.745f, 1.0f };
    theme.menuBackground = { 0.992f, 0.994f, 0.998f, 1.0f };
    theme.track = { 0.824f, 0.843f, 0.867f, 1.0f };
    theme.thumb = { 0.451f, 0.490f, 0.545f, 1.0f };

    // 悬停/按下都往更深处走：白底上提亮会看不清边界。
    theme.accentHover = { 0.063f, 0.322f, 0.729f, 1.0f };
    theme.accentPressed = { 0.047f, 0.263f, 0.627f, 1.0f };
    theme.onAccent = { 1.0f, 1.0f, 1.0f, 1.0f };
    theme.danger = { 0.741f, 0.157f, 0.133f, 1.0f };
    theme.gridLine = { 0.204f, 0.227f, 0.259f, 0.24f };
    theme.shadow = { 0.0f, 0.0f, 0.0f, 0.12f };
    theme.scrollTrack = { 0.0f, 0.0f, 0.0f, 0.10f };
    theme.floatingPanel = { 0.973f, 0.976f, 0.984f, 0.96f };
    theme.floatingShadow = { 0.0f, 0.0f, 0.0f, 0.12f };

    ApplyTypography(theme);
    return theme;
}

} // namespace ui
