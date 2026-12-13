#pragma once

#include "ui/Panel.h"
#include "ui/Glyphs.h"
#include "ui/Widgets.h"

#include <string>
#include <utility>
#include <vector>

namespace ui
{

// 按钮网格的排布结果。
//
// 面板只有一列宽时就是竖排图标条，拖宽后按可用宽度铺成多列——宽度是拿来做
// 排布的，不是留白。列数由宽度算出，行优先依次填充，整块网格在面板内居中。
struct IconGrid
{
    int columns = 0;
    int rows = 0;
    std::vector<gfx::Rect> buttons; // 只含真正放得下的按钮，索引即条目序号
};

// 按面板尺寸算出按钮网格。padding 是面板内边距（DIP），count 是条目个数。
// 命中登记与绘制都走这一份结果，两者不会错位。
IconGrid PlanIconGrid(const gfx::Rect& panel, float scale, float padding, int count);

// 图标列内容：等距的方形按钮，网格列数随面板宽度变化，选中态由宿主的当前
// 选中序号决定。按钮的几何在布局期登记为命中项，绘制按同一份几何走。
class IconListPanel final : public StaticPanel
{
public:
    // 段基址由宿主给：按钮 id 是 base + 条目序号，面板不知道自己占的是哪个数字段。
    // kNoWidget 表示尚未分配，此时不登记命中，按钮也就点不到。
    void SetIdBase(WidgetId base) noexcept { m_idBase = base; }
    WidgetId IdBase() const noexcept { return m_idBase; }

    // 条目标题：数量即按钮个数，文字由宿主决定。
    void SetTitles(std::vector<std::wstring> titles) { m_titles = std::move(titles); }
    const std::vector<std::wstring>& Titles() const noexcept { return m_titles; }

    // 每个按钮的图形，按条目序号对齐。少给或没给时按钮只画底板不画图形——
    // 图形与条目的对应关系是宿主的知识，面板只按序号取。
    void SetIcons(std::vector<Glyph> icons) { m_icons = std::move(icons); }

    // 当前选中序号（对应标题下标），决定哪个按钮画选中态。
    void SetActive(int index) noexcept { m_active = index; }
    int Active() const noexcept { return m_active; }

    // 按钮的点按：面板只报按钮 id，选中哪一个由宿主决定。
    void SetClickCallback(WidgetClick callback, void* context) noexcept
    {
        m_click = callback;
        m_clickContext = context;
    }

    PanelFrame Measure(const gfx::Rect& panel, float scale, const Theme& theme) const override;
    void BuildHits(const gfx::Rect& panel, float scale, const Theme& theme,
                   std::vector<PanelHit>& out) const override;
    // 键盘激活：按钮自己回答是否属于自己。
    bool Activate(WidgetId id) override;
    void Draw(const PanelPaint& paint) const override;

private:
    WidgetId m_idBase = kNoWidget;
    std::vector<std::wstring> m_titles;
    std::vector<Glyph> m_icons;
    int m_active = 0;
    WidgetClick m_click = nullptr;
    void* m_clickContext = nullptr;
    // 按钮的点击控件，与 m_titles 对齐：几何每次布局刷新，点击语义留在控件里。
    mutable std::vector<ClickWidget> m_buttons;
};

} // namespace ui
