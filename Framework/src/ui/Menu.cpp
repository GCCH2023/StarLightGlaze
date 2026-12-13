#include "ui/Menu.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Theme.h"

#include <algorithm>
#include <string_view>

namespace ui
{
namespace
{
    constexpr float kItemHeight = 30.0f;
    constexpr float kSeparatorHeight = 9.0f;
    constexpr float kVerticalPadding = 6.0f;
    constexpr float kHorizontalPadding = 12.0f;
    constexpr float kCheckSlot = 18.0f;
    constexpr float kShortcutGap = 28.0f;
    constexpr float kSubmenuSlot = 18.0f;
    constexpr float kMinWidth = 190.0f;
    constexpr float kMaxWidth = 340.0f;
    constexpr float kAnchorGap = 2.0f;

    gfx::Rect Expand(const gfx::Rect& rect, float margin)
    {
        return { rect.left - margin, rect.top - margin, rect.right + margin,
                 rect.bottom + margin };
    }

    wchar_t UpperAscii(wchar_t ch)
    {
        return ch >= L'a' && ch <= L'z' ? static_cast<wchar_t>(ch - L'a' + L'A') : ch;
    }

    std::wstring DisplayLabel(const MenuEntry& entry)
    {
        if (entry.mnemonic == 0)
        {
            return entry.label;
        }
        std::wstring text = entry.label;
        text += L'(';
        text += UpperAscii(entry.mnemonic);
        text += L')';
        return text;
    }
}

void MenuPopup::Layout(const gfx::Rect& anchor, std::vector<MenuEntry> entries, float scale,
                       const Theme& theme, gfx::ITextRenderer& text,
                       const gfx::Rect& windowBounds, MenuAnchor mode, float minWidth,
                       float maxHeight)
{
    m_scale = scale > 0.0f ? scale : 1.0f;
    m_entries = std::move(entries);
    m_itemBounds.assign(m_entries.size(), {});

    float contentWidth = 0.0f;
    for (const MenuEntry& entry : m_entries)
    {
        if (entry.separator)
        {
            continue;
        }
        float width = text.MeasureWidth(DisplayLabel(entry), theme.bodyStyle) +
                      text.MeasureWidth(entry.shortcut, theme.captionStyle) +
                      (kCheckSlot + kHorizontalPadding * 2.0f + kShortcutGap) * m_scale;
        if (entry.HasSubmenu())
        {
            width += kSubmenuSlot * m_scale;
        }
        contentWidth = std::max(contentWidth, width);
    }

    const float width = std::clamp(std::max(contentWidth, minWidth * m_scale),
                                   kMinWidth * m_scale, kMaxWidth * m_scale);
    m_contentHeight = kVerticalPadding * 2.0f * m_scale;
    for (const MenuEntry& entry : m_entries)
    {
        m_contentHeight += (entry.separator ? kSeparatorHeight : kItemHeight) * m_scale;
    }

    // 面板高度先受调用方上限约束，再受窗口可用高度约束；超出部分靠滚动查看。
    float height = m_contentHeight;
    if (maxHeight > 0.0f)
    {
        height = std::min(height, maxHeight * m_scale);
    }
    const float margin = 4.0f * m_scale;
    const float windowHeight = std::max(windowBounds.Height() - margin * 2.0f, 0.0f);
    height = std::min(height, windowHeight);

    float left = 0.0f;
    float top = 0.0f;
    if (mode == MenuAnchor::Right)
    {
        // 与父条目的首个像素对齐；右侧放不下时翻转到锚点左侧。
        left = anchor.right + kAnchorGap * m_scale;
        if (left + width > windowBounds.right - margin)
        {
            left = anchor.left - width - kAnchorGap * m_scale;
        }
        top = anchor.top - kVerticalPadding * m_scale;
    }
    else
    {
        left = anchor.left;
        // 先按面板高度挑一侧；两侧都放不下时选空间大的一侧，压缩高度交给滚动。
        // 右键菜单几乎总是贴着窗口底边弹出，只靠 clamp 会把它压在鼠标位置上——
        // 菜单盖住指针，看起来像点错了地方；翻上去之后指针下方那块内容仍然可见。
        const float belowTop = anchor.bottom + kAnchorGap * m_scale;
        const float aboveBottom = anchor.top - kAnchorGap * m_scale;
        const float spaceBelow = windowBounds.bottom - margin - belowTop;
        const float spaceAbove = aboveBottom - windowBounds.top - margin;
        if (height <= spaceBelow || (height > spaceAbove && spaceBelow >= spaceAbove))
        {
            top = belowTop;
            height = std::min(height, std::max(spaceBelow, 0.0f));
        }
        else
        {
            height = std::min(height, std::max(spaceAbove, 0.0f));
            top = aboveBottom - height;
        }
        if (height <= 0.0f)
        {
            // 锚点两侧都贴边（窗口过小）：退回窗口内贴边，至少保留一条可滚动区域。
            height = std::min(m_contentHeight, windowHeight);
            top = belowTop;
        }
    }
    left = std::clamp(left, windowBounds.left + margin,
                      std::max(windowBounds.right - margin - width, windowBounds.left + margin));
    top = std::clamp(top, windowBounds.top + margin,
                     std::max(windowBounds.bottom - margin - height, windowBounds.top + margin));
    m_bounds = { left, top, left + width, top + height };

    // 重贴（窗口缩放等）沿用原滚动位置，但必须落在新的有效范围内。
    m_scroll = std::clamp(m_scroll, 0.0f, MaxScroll());
    UpdateItemBounds();
}

void MenuPopup::UpdateItemBounds()
{
    float cursor = m_bounds.top + kVerticalPadding * m_scale - m_scroll;
    const float itemLeft = m_bounds.left + kHorizontalPadding * m_scale;
    const float itemRight = m_bounds.right - kHorizontalPadding * m_scale;
    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        const float entryHeight =
            (m_entries[i].separator ? kSeparatorHeight : kItemHeight) * m_scale;
        m_itemBounds[i] = { itemLeft, cursor, itemRight, cursor + entryHeight };
        cursor += entryHeight;
    }
}

float MenuPopup::MaxScroll() const noexcept
{
    return std::max(0.0f, m_contentHeight - m_bounds.Height());
}

void MenuPopup::ScrollBy(float delta)
{
    if (m_entries.empty())
    {
        return;
    }
    const float next = std::clamp(m_scroll + delta, 0.0f, MaxScroll());
    if (next == m_scroll)
    {
        return;
    }
    m_scroll = next;
    UpdateItemBounds();
}

void MenuPopup::ScrollByItems(int items)
{
    ScrollBy(static_cast<float>(items) * kItemHeight * m_scale);
}

void MenuPopup::RevealItem(int index)
{
    if (index < 0 || index >= static_cast<int>(m_itemBounds.size()))
    {
        return;
    }
    const gfx::Rect& item = m_itemBounds[static_cast<size_t>(index)];
    const float innerTop = m_bounds.top + kVerticalPadding * m_scale;
    const float innerBottom = m_bounds.bottom - kVerticalPadding * m_scale;
    if (item.top < innerTop)
    {
        ScrollBy(item.top - innerTop);
    }
    else if (item.bottom > innerBottom)
    {
        ScrollBy(item.bottom - innerBottom);
    }
}

void MenuPopup::Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme,
                     int hoveredItem, int pressedItem) const
{
    if (m_entries.empty() || m_bounds.IsEmpty())
    {
        return;
    }

    const float scale = m_scale;
    const float radius = 6.0f * scale;

    renderer.FillRoundedRect(Expand(m_bounds, 7.0f * scale), radius + 7.0f * scale,
                             { 0.0f, 0.0f, 0.0f, 0.35f });
    renderer.FillRoundedRect(m_bounds, radius, theme.menuBackground);
    renderer.StrokeRoundedRect(m_bounds, radius, std::max(1.0f, scale), theme.border);

    const float maxScroll = MaxScroll();
    if (maxScroll > 0.0f)
    {
        // 滚动时条目的矩形会越过弹层，必须裁剪在面板内。
        renderer.PushClip(m_bounds);
    }

    for (size_t i = 0; i < m_entries.size(); ++i)
    {
        const MenuEntry& entry = m_entries[i];
        const gfx::Rect& item = m_itemBounds[i];

        if (entry.separator)
        {
            const float y = (item.top + item.bottom) * 0.5f;
            renderer.FillRect({ item.left + 4.0f * scale, y, item.right - 4.0f * scale,
                                y + std::max(1.0f, scale) },
                              theme.border);
            continue;
        }

        const int index = static_cast<int>(i);
        const bool hot = index == hoveredItem && entry.enabled;
        const bool down = index == pressedItem && entry.enabled;
        if (hot || down)
        {
            renderer.FillRoundedRect(item, 4.0f * scale,
                                     down ? theme.controlPressed : theme.controlHover);
        }

        const float centerY = (item.top + item.bottom) * 0.5f;
        if (entry.checked)
        {
            const float size = 6.0f * scale;
            const gfx::Rect marker{ item.left + 5.0f * scale, centerY - size,
                                    item.left + 5.0f * scale + size * 2.0f, centerY + size };
            renderer.FillRoundedRect(marker, size, theme.accent);
        }

        gfx::TextStyle labelStyle = theme.bodyStyle;
        labelStyle.color = entry.enabled ? theme.textPrimary : theme.textSecondary;
        if (!entry.enabled)
        {
            labelStyle.color.a *= 0.45f;
        }
        const gfx::Rect labelRect{ item.left + kCheckSlot * scale, item.top,
                                   item.right, item.bottom };
        const std::wstring display = DisplayLabel(entry);
        text.DrawTextLeft(renderer, labelRect, 0.0f, display, labelStyle);
        if (entry.mnemonic != 0)
        {
            const size_t letterIndex = display.size() - 2;
            const float prefixWidth =
                text.MeasureWidth(std::wstring_view(display).substr(0, letterIndex), labelStyle);
            const float letterWidth =
                text.MeasureWidth(std::wstring_view(display).substr(letterIndex, 1), labelStyle);
            const float baseline = item.top + (item.Height() + text.Ascent(labelStyle) -
                                               text.Descent(labelStyle)) * 0.5f;
            const float underlineTop = baseline + 1.0f * scale;
            renderer.FillRect({ labelRect.left + prefixWidth, underlineTop,
                                labelRect.left + prefixWidth + letterWidth,
                                underlineTop + std::max(1.0f, scale) },
                              labelStyle.color);
        }

        if (!entry.shortcut.empty())
        {
            gfx::TextStyle shortcutStyle = theme.captionStyle;
            shortcutStyle.color.a = entry.enabled ? 1.0f : 0.45f;
            text.DrawTextRight(renderer, item, 4.0f * scale, entry.shortcut, shortcutStyle);
        }

        if (entry.HasSubmenu())
        {
            gfx::TextStyle arrowStyle = theme.captionStyle;
            arrowStyle.color = hot || down ? theme.textPrimary : theme.textSecondary;
            if (!entry.enabled)
            {
                arrowStyle.color.a *= 0.45f;
            }
            text.DrawTextRight(renderer, item, 2.0f * scale, L"›", arrowStyle);
        }
    }

    if (maxScroll > 0.0f)
    {
        renderer.PopClip();

        const float barWidth = 4.0f * scale;
        const float barLeft = m_bounds.right - 8.0f * scale;
        const float innerTop = m_bounds.top + kVerticalPadding * scale;
        const float innerBottom = m_bounds.bottom - kVerticalPadding * scale;
        const float trackHeight = innerBottom - innerTop;
        const float thumbHeight =
            std::clamp(trackHeight * m_bounds.Height() / m_contentHeight,
                       std::min(24.0f * scale, trackHeight), trackHeight);
        const float thumbTop =
            innerTop + (trackHeight - thumbHeight) * (m_scroll / maxScroll);

        gfx::Color trackColor = theme.border;
        trackColor.a *= 0.6f;
        renderer.FillRoundedRect({ barLeft, innerTop, barLeft + barWidth, innerBottom },
                                 barWidth * 0.5f, trackColor);
        renderer.FillRoundedRect({ barLeft, thumbTop, barLeft + barWidth,
                                   thumbTop + thumbHeight },
                                 barWidth * 0.5f, theme.textSecondary);
    }
}

void MenuPopup::Clear()
{
    m_bounds = {};
    m_entries.clear();
    m_itemBounds.clear();
    m_contentHeight = 0.0f;
    m_scroll = 0.0f;
}

int MenuPopup::HitTestItem(float x, float y) const
{
    if (m_bounds.IsEmpty() || !m_bounds.Contains(x, y))
    {
        return -1;
    }
    for (size_t i = 0; i < m_itemBounds.size(); ++i)
    {
        if (m_entries[i].separator)
        {
            continue;
        }
        if (m_itemBounds[i].Contains(x, y))
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool MenuPopup::ItemBounds(int index, gfx::Rect* outBounds) const
{
    if (outBounds == nullptr || index < 0 ||
        index >= static_cast<int>(m_itemBounds.size()))
    {
        return false;
    }
    *outBounds = m_itemBounds[static_cast<size_t>(index)];
    return true;
}

} // namespace ui
