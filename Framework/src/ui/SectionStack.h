#pragma once

#include "gfx/Types.h"

#include <string>
#include <vector>

namespace ui
{

// 垂直堆叠的可折叠分节容器。
// 只负责标题条/内容区的几何与命中，内容由调用方在 ContentBounds 内自行绘制，
// 这样属性面板、工具选项等不同内容可以共用同一套折叠与间距规则。
class SectionStack final
{
public:
    struct Item
    {
        std::wstring title;
        // 展开时内容区的高度（DIP）。
        float contentHeight = 0.0f;
        bool expanded = true;
        // 与上一分节之间的间距（DIP）；第一项忽略。
        float gapBefore = 6.0f;
    };

    void SetItems(std::vector<Item> items);

    int Count() const noexcept { return static_cast<int>(m_items.size()); }
    Item& ItemAt(int index);
    const Item& ItemAt(int index) const;
    bool IsExpanded(int index) const;
    void SetExpanded(int index, bool expanded);

    // 从 top 开始自上而下排版，返回最后一节的底部；折叠的分节内容区为空矩形。
    float Layout(float left, float right, float top, float scale);
    const gfx::Rect& HeaderBounds(int index) const;
    const gfx::Rect& ContentBounds(int index) const;

    // 命中标题条；不在任何标题上返回 -1。
    int HitHeader(float x, float y) const;

private:
    std::vector<Item> m_items;
    std::vector<gfx::Rect> m_headers;
    std::vector<gfx::Rect> m_contents;
};

} // namespace ui
