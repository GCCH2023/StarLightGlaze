#pragma once

#include "gfx/Types.h"

#include <string>
#include <string_view>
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

struct TabItem
{
    std::wstring title;
    // 禁用标签只展示，不可选中；用于"暂不可用"的页。
    bool enabled = true;
    bool closable = false;
};

// 水平标签条：在给定矩形内分配宽度，只保存条目、选中态与几何。
// 数量多到等分宽度不足最小宽度时改为横向滚动，避免标题被压成一条竖线。
// 点击/键盘分发由调用方接入，绘制与命中测试共用同一份 Layout 结果。
class TabBar final
{
public:
    void SetItems(std::vector<TabItem> items);
    const std::vector<TabItem>& Items() const noexcept { return m_items; }
    int Count() const noexcept { return static_cast<int>(m_items.size()); }

    void SetSelected(int index);
    int Selected() const noexcept { return m_selected; }
    std::wstring_view SelectedTitle() const noexcept;

    // 每个标签的最小宽度；0 表示始终按数量等分（不滚动）。
    void SetMinTabWidth(float width);
    // bounds 为标签条整体矩形；标签按数量等分，scale 用于描边与标签内边距。
    void Layout(const gfx::Rect& bounds, float scale);
    const gfx::Rect& Bounds() const noexcept { return m_bounds; }
    // 布局后的实际标签宽度；标题在绘制时按该宽度自动省略。
    float TabWidth() const noexcept { return m_tabWidth; }
    gfx::Rect TabBounds(int index) const;
    // 横向滚动：内容不超出可视区时无效果。
    void ScrollBy(float delta);
    // 把指定标签滚进可视区（切换文档后调用）。
    void EnsureVisible(int index);
    // 命中标签下标；不在标签条内返回 -1。
    int HitTest(float x, float y) const;
    // 命中且可选中；禁用标签与空白处返回 -1。
    int HitTestEnabled(float x, float y) const;
    // 关闭按钮命中；不可关闭或不在按钮内返回 -1。
    int HitTestClose(float x, float y) const;
    gfx::Rect CloseBounds(int index) const;

    void Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme,
              int hovered) const;

private:
    std::vector<TabItem> m_items;
    std::vector<gfx::Rect> m_tabs;
    int m_selected = 0;
    gfx::Rect m_bounds;
    float m_scale = 1.0f;
    float m_minTabWidth = 0.0f;
    float m_tabWidth = 0.0f;
    float m_contentWidth = 0.0f;
    float m_offset = 0.0f;
};

} // namespace ui
