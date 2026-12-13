#pragma once

#include "gfx/Types.h"

#include <string>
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

struct MenuEntry
{
    std::wstring label;
    std::wstring shortcut;
    int command = 0;
    bool enabled = true;
    bool checked = false;
    bool separator = false;
    // 助记字母：以 (X) 形式追加在标签后并绘制下划线，0 表示无。
    wchar_t mnemonic = 0;
    // 非空表示该条目带子菜单，右侧显示展开箭头。
    std::vector<MenuEntry> children;
    // 可选命令参数：菜单只负责把它透传给命令分发，不解释内容。
    // 例如「导出为」的子项用稳定格式 id 指定目标编码器。
    std::wstring tag;

    bool HasSubmenu() const noexcept { return !children.empty(); }
};

enum class MenuAnchor
{
    Below, // 紧贴锚点下方展开（菜单栏、右键）
    Right  // 紧贴锚点右侧展开，空间不足时翻转到左侧（子菜单）
};

// 弹出菜单：由调用方提供条目，本类只负责几何、绘制与命中测试。
class MenuPopup final
{
public:
    // anchor 为菜单栏按钮矩形，弹出层紧贴其下展开并限制在 windowBounds 内。
    // minWidth 供下拉列表等需要与触发控件同宽的场景使用（单位 DIP）。
    // maxHeight 为 0 表示只受窗口高度限制；超出时条目改为滚动展示。
    void Layout(const gfx::Rect& anchor, std::vector<MenuEntry> entries, float scale,
                const Theme& theme, gfx::ITextRenderer& text,
                const gfx::Rect& windowBounds, MenuAnchor mode = MenuAnchor::Below,
                float minWidth = 0.0f, float maxHeight = 0.0f);

    void Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme,
              int hoveredItem, int pressedItem) const;

    void Clear();

    // 滚轮按条目步进；越界自动收敛，只有真的移动了才更新条目矩形。
    void ScrollByItems(int items);
    void ScrollBy(float delta);
    // 把条目滚进可视区（键盘导航、打开时定位当前项）。
    void RevealItem(int index);

    float Scroll() const noexcept { return m_scroll; }
    float MaxScroll() const noexcept;
    bool CanScroll() const noexcept { return MaxScroll() > 0.0f; }

    // 返回命中的条目下标；分隔符与空白返回 -1。
    int HitTestItem(float x, float y) const;
    // 条目（含分隔符）的矩形，供子菜单定位。
    bool ItemBounds(int index, gfx::Rect* outBounds) const;

    const gfx::Rect& Bounds() const noexcept { return m_bounds; }
    const std::vector<MenuEntry>& Entries() const noexcept { return m_entries; }
    bool IsOpen() const noexcept { return !m_entries.empty(); }

private:
    void UpdateItemBounds();

    gfx::Rect m_bounds;
    std::vector<MenuEntry> m_entries;
    std::vector<gfx::Rect> m_itemBounds;
    float m_scale = 1.0f;
    float m_contentHeight = 0.0f;
    float m_scroll = 0.0f;
};

} // namespace ui
