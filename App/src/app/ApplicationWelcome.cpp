#include "app/Application.h"

#include "app/Command.h"
#include "app/DocumentIO.h"
#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Theme.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

namespace app
{

namespace
{

// 欢迎页的排版尺寸，单位 DIP：卡片宽度固定，高度按内容累加后垂直居中。
constexpr float kCardWidth = 420.0f;
constexpr float kCardPadding = 28.0f;
constexpr float kCardMinWidth = 200.0f;
constexpr float kCardMinTopGap = 20.0f;
constexpr float kTitleGap = 4.0f;
constexpr float kActionTopGap = 26.0f;
constexpr float kActionHeight = 40.0f;
constexpr float kActionGap = 8.0f;
constexpr float kActionPadding = 14.0f;
constexpr float kSectionTopGap = 24.0f;
constexpr float kSectionHeaderHeight = 22.0f;
constexpr float kRowHeight = 32.0f;
constexpr float kEmptyRowHeight = 30.0f;
// 最近文件行：文件名占左侧这一段比例，剩下留给父目录。
constexpr float kNameShare = 0.62f;

} // namespace

Application::WelcomeLayout Application::BuildWelcomeLayout() const
{
    WelcomeLayout layout;
    if (m_canvasBounds.IsEmpty())
    {
        return layout;
    }

    const ui::Theme& theme = m_uiHost.ThemeRef();
    const float scale = m_uiHost.DpiScale();
    const float pad = kCardPadding * scale;

    // 行高按字号推算：这里只需要一个稳定的排版高度，文字本身由
    // DrawTextLeft 在各自的矩形里垂直居中，不依赖真实上升/下降值。
    // 刻意不调 TextRenderer::LineHeight —— 那个函数会写测量缓存，
    // 一旦调用，布局函数就不能是 const，命中测试也得跟着变成非 const。
    const float titleH = theme.titleStyle.size * 1.45f * scale;
    const float captionH = theme.captionStyle.size * 1.5f * scale;
    const std::size_t recentCount = m_docIO.RecentFiles().size();
    const float listH = recentCount == 0 ? kEmptyRowHeight * scale
                                         : static_cast<float>(recentCount) * kRowHeight * scale;

    const float contentH = pad * 2.0f + titleH + kTitleGap * scale + captionH +
                           kActionTopGap * scale +
                           (kActionHeight * 3.0f + kActionGap * 2.0f) * scale +
                           kSectionTopGap * scale + kSectionHeaderHeight * scale + listH;
    const float available = m_canvasBounds.Width() - pad;
    const float width = std::min(kCardWidth * scale, std::max(available, kCardMinWidth * scale));

    const float left = m_canvasBounds.left + (m_canvasBounds.Width() - width) * 0.5f;
    // 画布太矮时不强求垂直居中，至少留出上边距，超出部分由裁剪兜住。
    const float top = std::max(m_canvasBounds.top + kCardMinTopGap * scale,
                               m_canvasBounds.top + (m_canvasBounds.Height() - contentH) * 0.5f);
    layout.card = { left, top, left + width, top + contentH };

    const float x0 = left + pad;
    const float x1 = left + width - pad;
    float y = top + pad;
    layout.titleRect = { x0, y, x1, y + titleH };
    y = layout.titleRect.bottom + kTitleGap * scale;
    layout.subtitleRect = { x0, y, x1, y + captionH };
    y = layout.subtitleRect.bottom + kActionTopGap * scale;
    layout.newAction = { x0, y, x1, y + kActionHeight * scale };
    y = layout.newAction.bottom + kActionGap * scale;
    layout.quickNewAction = { x0, y, x1, y + kActionHeight * scale };
    y = layout.quickNewAction.bottom + kActionGap * scale;
    layout.openAction = { x0, y, x1, y + kActionHeight * scale };
    y = layout.openAction.bottom + kSectionTopGap * scale;
    layout.sectionHeader = { x0, y, x1, y + kSectionHeaderHeight * scale };
    y = layout.sectionHeader.bottom;

    if (recentCount == 0)
    {
        layout.emptyHint = { x0, y, x1, y + kEmptyRowHeight * scale };
        return layout;
    }

    layout.rows.reserve(recentCount);
    for (std::size_t i = 0; i < recentCount; ++i)
    {
        layout.rows.push_back({ x0, y, x1, y + kRowHeight * scale });
        y += kRowHeight * scale;
    }
    return layout;
}

int Application::WelcomeHoverAt(int x, int y) const
{
    const WelcomeLayout layout = BuildWelcomeLayout();
    if (layout.card.IsEmpty())
    {
        return 0;
    }

    const float fx = static_cast<float>(x);
    const float fy = static_cast<float>(y);
    if (!layout.card.Contains(fx, fy))
    {
        return 0;
    }
    if (layout.newAction.Contains(fx, fy))
    {
        return 1;
    }
    if (layout.quickNewAction.Contains(fx, fy))
    {
        return 2;
    }
    if (layout.openAction.Contains(fx, fy))
    {
        return 3;
    }
    for (std::size_t i = 0; i < layout.rows.size(); ++i)
    {
        if (layout.rows[i].Contains(fx, fy))
        {
            return static_cast<int>(i) + 4;
        }
    }
    return 0;
}

void Application::DrawWelcomeScreen()
{
    if (!m_uiHost.D3D().IsReady())
    {
        return;
    }

    const WelcomeLayout layout = BuildWelcomeLayout();
    if (layout.card.IsEmpty())
    {
        return;
    }

    gfx::UiRenderer& renderer = m_uiHost.Renderer();
    gfx::TextRenderer& text = m_uiHost.Text();
    const ui::Theme& theme = m_uiHost.ThemeRef();
    const float scale = m_uiHost.DpiScale();
    const float hairline = std::max(1.0f, scale);
    const float cardRadius = std::max(theme.cornerRadius * 1.6f, 8.0f * scale);
    const float itemRadius = std::max(theme.cornerRadius, 4.0f * scale);

    renderer.PushClip(m_canvasBounds);

    // 卡片：投影略向下偏移，和导航器浮动卡片保持同一套投影语言。
    renderer.FillRoundedRect(
        { layout.card.left, layout.card.top + 4.0f * scale, layout.card.right,
          layout.card.bottom + 4.0f * scale },
        cardRadius, theme.shadow);
    renderer.FillRoundedRect(layout.card, cardRadius, theme.panelBackground);
    renderer.StrokeRoundedRect(layout.card, cardRadius, hairline, theme.border);

    gfx::TextStyle title = theme.titleStyle;
    title.color = theme.textPrimary;
    text.DrawTextLeft(renderer, layout.titleRect, 0.0f, L"StarLightGlaze", title);

    gfx::TextStyle caption = theme.captionStyle;
    caption.color = theme.textSecondary;
    text.DrawTextLeft(renderer, layout.subtitleRect, 0.0f, L"新建或打开一个文档开始编辑", caption);

    const auto drawAction = [&](const gfx::Rect& rect, const wchar_t* label,
                                const wchar_t* shortcut, int hoverCode)
    {
        const bool hovered = m_welcomeHover == hoverCode;
        renderer.FillRoundedRect(rect, itemRadius,
                                 hovered ? theme.controlHover : theme.panelRaised);
        renderer.StrokeRoundedRect(rect, itemRadius, hairline,
                                   hovered ? theme.accent : theme.border);
        gfx::TextStyle body = theme.bodyStyle;
        body.color = theme.textPrimary;
        text.DrawTextLeft(renderer, rect, kActionPadding * scale, label, body);
        text.DrawTextRight(renderer, rect, kActionPadding * scale, shortcut, caption);
    };
    drawAction(layout.newAction, L"新建图像", L"Ctrl+N", 1);
    // 右侧顺带显示将要沿用的尺寸，用户点之前就知道会建多大的图。
    const std::wstring quickHint = std::format(L"{} × {}", m_state.documentDefaults.width,
                                               m_state.documentDefaults.height);
    drawAction(layout.quickNewAction, L"按上次设置新建", quickHint.c_str(), 2);
    drawAction(layout.openAction, L"打开图像", L"Ctrl+O", 3);

    text.DrawTextLeft(renderer, layout.sectionHeader, 0.0f, L"最近打开", caption);

    const std::vector<std::wstring>& recent = m_docIO.RecentFiles();
    if (layout.rows.empty())
    {
        text.DrawTextLeft(renderer, layout.emptyHint, 0.0f, L"还没有最近打开的文件", caption);
    }
    for (std::size_t i = 0; i < layout.rows.size(); ++i)
    {
        const gfx::Rect& row = layout.rows[i];
        if (m_welcomeHover == static_cast<int>(i) + 4)
        {
            renderer.FillRoundedRect(row, itemRadius, theme.controlHover);
        }
        const std::filesystem::path path(recent[i]);
        // 文件名在左、父目录压暗在右：同名文件靠目录区分，各自独立截断，不会互相压字。
        const float nameRight = row.left + (row.Width() - kActionPadding * scale) * kNameShare;
        gfx::TextStyle name = theme.bodyStyle;
        name.color = theme.textPrimary;
        text.DrawTextClipped(renderer, { row.left, row.top, nameRight, row.bottom },
                             kActionPadding * scale, path.filename().wstring(), name);
        const gfx::Rect dirRect{ nameRight + 8.0f * scale, row.top, row.right, row.bottom };
        text.DrawTextClipped(renderer, dirRect, 0.0f, path.parent_path().wstring(), caption);
    }

    renderer.PopClip();
}

bool Application::HandleWelcomePrimaryClick(int x, int y)
{
    if (HasDocument() || !CanvasContains(x, y))
    {
        return false;
    }

    // 命中与绘制共用同一份布局，滚轮/缩放改变画布尺寸后也不会错位。
    const int hover = WelcomeHoverAt(x, y);
    if (hover == 0)
    {
        // 卡片内的空白处：吃掉这一下，避免穿透到画布。
        return BuildWelcomeLayout().card.Contains(static_cast<float>(x), static_cast<float>(y));
    }
    if (hover == 1)
    {
        ExecuteMenuCommand(static_cast<int>(Command::NewDocument));
        return true;
    }
    if (hover == 2)
    {
        RequestNewDocumentWithLastSettings();
        return true;
    }
    if (hover == 3)
    {
        ExecuteMenuCommand(static_cast<int>(Command::OpenDocument));
        return true;
    }

    const std::size_t index = static_cast<std::size_t>(hover - 4);
    const std::vector<std::wstring>& recent = m_docIO.RecentFiles();
    if (index >= recent.size())
    {
        return false;
    }
    // 路径按值取出：打开失败会弹框、甚至改动最近列表，期间引用可能失效。
    std::wstring path = recent[index];
    ExecuteMenuCommand(static_cast<int>(Command::OpenRecent), std::move(path));
    return true;
}

} // namespace app
