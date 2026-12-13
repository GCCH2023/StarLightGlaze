#pragma once

#include "gfx/Types.h"
#include "ui/AreaKey.h"
#include "ui/Panel.h"
#include "ui/Toolbar.h"
#include "ui/Widgets.h"

#include <memory>
#include <string>
#include <utility>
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

enum class SplitAxis
{
    None,
    Horizontal,
    Vertical
};

// 一个叶子怎么画、怎么命中，与它是哪个面板无关。
// 框架只认这些行为类别：新增面板（只要它是一块带标题的停靠面板）走 Panel，
// 不必往这里加枚举项，更不必改 Area 的任何分支。
enum class AreaStyle
{
    // 根容器：铺满窗口底色。
    Root,
    // 分割容器：本身不绘制，内容由子区域负责。
    Container,
    // 标题栏：两行，带菜单按钮与窗口三键。
    Header,
    // 工具栏：横向按钮带，内容挂在按钮右侧。
    Toolbar,
    // 工具列：短标题、内容贴左、右边线。与 Panel 的区别只在边线方向与标题高度。
    ToolColumn,
    // 主视图区：只画背景与视口描边，内容由应用按视图变换自行绘制。
    Canvas,
    // 停靠面板：底板 + 左边线 + 标题 + 标题下的分隔线，其余交给内容。
    Panel,
    // 状态栏：顶边线 + 文本。
    StatusBar,
};

using SplitPath = std::vector<size_t>;

// 分割条句柄：path 是从根到分割节点沿途的子索引，boundary 是第 boundary 与
// boundary+1 个子项之间的边界。布局树会随窗口重建，按路径寻址比保存指针稳定。
struct SplitHandle
{
    SplitPath path;
    int boundary = -1;

    bool Valid() const noexcept { return boundary >= 0; }
    bool operator==(const SplitHandle& other) const noexcept
    {
        return boundary == other.boundary && path == other.path;
    }
    bool operator!=(const SplitHandle& other) const noexcept { return !(*this == other); }
};

// 可嵌套的布局树：分支按轴向切分，叶子持有具体的界面区域。
// 叶子的控件矩形在布局阶段一次算好，绘制与命中测试共用同一份几何。
class Area final
{
public:
    // style 决定怎么画，key 决定它是谁。同一个 key 可以出现多次，只有查树时才有意义。
    static std::unique_ptr<Area> MakeLeaf(AreaStyle style, AreaKey key = kNoAreaKey,
                                          std::wstring title = {}, float fixedExtent = 0.0f);
    static std::unique_ptr<Area> MakeSplit(SplitAxis axis,
                                           std::vector<std::unique_ptr<Area>> children,
                                           std::vector<float> weights = {},
                                           float fixedExtent = 0.0f,
                                           AreaStyle style = AreaStyle::Container,
                                           AreaKey key = kNoAreaKey);

    void Layout(const gfx::Rect& bounds, float scale, const Theme& theme);
    void Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme,
              const UiState& state) const;

    // 命中分割条：grab 为边界两侧的容差（像素）。命中时填充 handle 并返回 true。
    // 只在显式开启拖动的分割节点（SetSplittersEnabled）上生效。
    bool HitSplitter(float x, float y, float grab, SplitHandle* handle) const;
    // 按路径取节点；空路径返回自身，越界返回 nullptr。
    Area* Resolve(const SplitPath& path);
    const Area* Resolve(const SplitPath& path) const;
    // 沿轴移动边界 deltaPx：固定尺寸的一侧改变自身尺寸，两侧都弹性时按权重分摊。
    // minPx 为被压缩一侧允许的最小像素尺寸。
    void MoveBoundary(int boundary, float deltaPx, float minPx);

    SplitAxis Axis() const noexcept { return m_axis; }
    int ChildCount() const noexcept { return static_cast<int>(m_children.size()); }
    const Area* ChildAt(int index) const;
    // 子项在弹性分配中的权重；固定尺寸的子项也返回设置值，写回布局树时统一处理。
    float ChildWeight(int index) const noexcept;
    void SetTitle(std::wstring title) { m_title = std::move(title); }
    float FixedExtent() const noexcept { return m_fixedExtent; }
    void SetFixedExtent(float value) noexcept { m_fixedExtent = value; }
    // 该区域被压缩时的最小尺寸（DIP），拖动边界时用于兜底。
    void SetMinExtent(float dip) noexcept { m_minExtent = dip; }
    float MinExtent() const noexcept { return m_minExtent; }
    // 该区域沿 axis 这条轴的最小长度（DIP）。分割节点如果和 axis 同轴，取子项之和；
    // 不同轴时这条边由所有子项共享，取其中最大的一个——总之不会因为换过邻居
    // 就把容器的最小宽度丢掉。
    float MinAlong(SplitAxis axis) const;
    // 该区域被拖大时的上限（DIP），0 表示不限制。窄条形区域（工具列）靠它兜底。
    void SetMaxExtent(float dip) noexcept { m_maxExtent = dip; }
    float MaxExtent() const noexcept { return m_maxExtent; }
    // 固定高度的界面条（标题栏、工具栏、状态栏）不开放拖动。
    void SetSplittersEnabled(bool enabled) noexcept { m_splittersEnabled = enabled; }

    // 返回该坐标命中的控件；落在空白区域时返回 kNoWidget。
    // 面板叶子的内容命中由 PanelWidget 负责，滚动偏移也在那里叠加；
    // 命中形状不在这里判断：登记了控件本体的命中项由控件自己回答（默认矩形）。
    WidgetId HitTest(float x, float y, const UiState& state) const;
    // 与 HitTest 同一套顺序，但返回命中项的控件本体；命中项没登记控件时返回 nullptr。
    // 框架用它把指针直接投给控件，面板不必再按 id 二次分发。
    Widget* HitWidget(float x, float y, const UiState& state) const;
    void CollectWidgets(std::vector<WidgetId>& out) const;
    // 按身份查找第一个匹配的区域（分割节点也可以带身份，例如侧栏容器）。
    const Area* FindKey(AreaKey key) const;
    // 查找控件的布局矩形（滚动区域返回未偏移的内容坐标）。
    bool FindWidget(WidgetId id, gfx::Rect* outBounds) const;
    // 让所在面板把焦点控件滚进视口；静态控件只需确认它仍存在。
    bool RevealWidget(WidgetId id);
    // 面板内容协议：设置后该叶子的内容几何、命中与绘制都由宿主负责，
    // 框架只保留底板、标题与分隔线。
    void SetPanel(std::shared_ptr<PanelWidget> panel) { m_panel = std::move(panel); }
    const PanelWidget* Panel() const noexcept { return m_panel.get(); }
    // 可写版本：输入会话要改内容自己的交互状态。
    PanelWidget* EditablePanel() noexcept { return m_panel.get(); }
    // 按树序把挂了面板的叶子收进 out。宿主在布局后调一次存下来，按下时只需
    // 遍历这几项，不必每次从根走完整棵树。
    void CollectPanelAreas(std::vector<Area*>& out);
    // 该点是否落在本叶子的面板内容区。工具栏前面那条按钮带不算内容区，
    // 落在按钮上的点不该被面板认领。
    bool PanelContains(float x, float y) const noexcept
    {
        return m_panel != nullptr && m_panelArea.Contains(x, y);
    }
    // 工具栏内容，需在 Layout 前设置。
    void SetToolbarItems(std::vector<ToolbarItem> items);
    // 标题栏菜单按钮的文字，需在 Layout 前设置：数量决定按钮个数，
    // 控件层不假设任何具体文字。其余文案由各面板自持。
    void SetMenuTitles(std::vector<std::wstring> titles);

    AreaKey Key() const noexcept { return m_key; }
    // 绘制与命中用的行为类别：创建时由调用方给定，之后不再变。
    AreaStyle Style() const noexcept { return m_style; }
    const gfx::Rect& Bounds() const noexcept { return m_bounds; }
    // 最近一次 Layout 得到的分帧（标题带、内容区、滚动条）。面板没挂 PanelWidget
    // 时全为空——"没有标题带"和"标题带在别处"因此能分开，拖拽命中就按它判定。
    const PanelFrame& Frame() const noexcept { return m_frame; }
    // 最近一次 Layout 用的缩放（DIP → 像素）。
    float Scale() const noexcept { return m_scale; }

private:
    void BuildHitItems(const Theme& theme);
    void DrawLeaf(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme,
                  const UiState& state) const;
    float Weight(size_t index) const noexcept;
    // 本容器里的弹性子项还能让出多少 DIP：上一次布局分到的弹性长度，减去它们
    // 各自的最小长度。拖动固定项加宽时，能往上涨多少就看这个数。
    float FlexibleSlack(float scale) const;
    const ToolbarItem* FindToolbarItem(WidgetId id) const;

    AreaKey m_key = kNoAreaKey;
    AreaStyle m_style = AreaStyle::Container;
    SplitAxis m_axis = SplitAxis::None;
    std::wstring m_title;
    float m_fixedExtent = 0.0f;
    float m_minExtent = 0.0f;
    float m_maxExtent = 0.0f;
    // 上一次 Layout 得到的弹性空间与权重总和，供拖动边界时换算像素与权重。
    float m_flexibleSpace = 0.0f;
    float m_weightTotal = 0.0f;
    bool m_splittersEnabled = false;
    std::vector<std::unique_ptr<Area>> m_children;
    std::vector<float> m_weights;
    std::vector<PanelHit> m_hitItems;
    std::vector<ToolbarItem> m_toolbar;
    // 标题栏菜单按钮的文字；绘制与命中个数都读它，避免两处数量不一致。
    std::vector<std::wstring> m_menuTitles;
    // 宿主注入的面板内容；为空时该叶子只画底板。
    std::shared_ptr<PanelWidget> m_panel;
    // 布局期算好的面板分帧，命中、查找与绘制共用，避免每帧重算。
    PanelFrame m_frame;
    // 面板内容可用的矩形：普通面板就是区域本身，工具栏则是按钮之后剩下的那一段。
    gfx::Rect m_panelArea;
    gfx::Rect m_bounds;
    float m_scale = 1.0f;
};

} // namespace ui
