#pragma once

#include "ui/Area.h"
#include "ui/LayoutTree.h"
#include "ui/PanelDock.h"
#include "ui/Splitter.h"

#include <functional>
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

class ScrollablePanel;
class ScrollView;
class WidgetTree;
struct Theme;

// 应用提供的布局策略：框架只按这些回调认识"哪个键是什么"。
// 区域身份、标题、默认尺寸、能否最大化、显隐时插回哪里，全部由使用方决定。
struct LayoutPolicy
{
    std::function<LayoutNode()> defaultLayout;
    std::function<AreaStyle(AreaKey)> styleOf;
    std::function<bool(AreaKey)> isPanel;
    std::function<bool(AreaKey)> canMaximize;
    std::function<float(AreaKey)> minExtent;
    std::function<float(AreaKey)> fixedExtent;
    std::function<float(AreaKey)> maxExtent;
    std::function<std::wstring(AreaKey)> name;
    // 面板显隐：把面板插回默认位置 / 从树里摘掉（摘除后必须仍保留 canvas）。
    std::function<bool(LayoutNode&, AreaKey)> insertDefault;
    std::function<bool(LayoutNode&, AreaKey, AreaKey)> removeLeaf;
    // 关掉某个面板是否要退出当前最大化（侧栏容器与其成员之间的关系由应用决定）。
    std::function<bool(AreaKey maximized, AreaKey hidden)> hideCancelsMaximize;
    // 最大化前确保目标出现在树上；返回 false 表示无法补回。
    std::function<bool(LayoutNode&, AreaKey)> ensureVisibleForMaximize;
    // 滚轮一格对应的滚动位移（正值表示向下滚）。
    std::function<float(AreaKey, float)> scrollStep;
    // 没有出现在树上时的补回顺序，以及参与滚动的面板区域。
    std::vector<AreaKey> hiddenPanelOrder;
    std::vector<AreaKey> scrollAreas;
    AreaTokens tokens;
    AreaKey root = kNoAreaKey;
    AreaKey canvas = kNoAreaKey;
    AreaKey header = kNoAreaKey;
    float headerHeight = 0.0f;
};

// 应用注册的语义回调：框架只报告"布局发生了什么"，
// 重建几何、保存工作区与业务副作用仍由使用方决定。
struct LayoutCallbacks
{
    std::function<void(const SplitHandle&)> splitterStarted;
    std::function<void()> splitterMoved;
    std::function<void(bool committed)> splitterFinished;
    // 面板滚动后：应用据此同步行内编辑锚点等业务状态。
    std::function<void(AreaKey)> scrolled;
    std::function<void()> invalidate;
};

// 界面布局宿主：持有存储树、最大化状态、停靠会话、分割条会话与面板滚动模型。
// 它只认识"键"与策略回调，不认识属性面板、图层或画布这些具体业务。
class LayoutHost final
{
public:
    void Configure(LayoutPolicy policy, LayoutCallbacks callbacks);
    void SetWidgets(WidgetTree& widgets) noexcept { m_widgets = &widgets; }
    void SetDoubleClick(uint32_t timeMs, int spanX, int spanY) noexcept
    {
        m_dock.SetDoubleClick(timeMs, spanX, spanY);
    }

    // ---- 存储树 ----
    LayoutNode& Tree() noexcept { return m_tree; }
    const LayoutNode& Tree() const noexcept { return m_tree; }
    void SetTree(LayoutNode tree) { m_tree = std::move(tree); }

    // 回到默认布局，并退出最大化。
    void Reset();

    LayoutNode* Node(AreaKey kind) { return FindNode(m_tree, kind); }
    const LayoutNode* Node(AreaKey kind) const { return FindNode(m_tree, kind); }
    bool Visible(AreaKey kind) const { return ContainsKey(m_tree, kind); }

    float FixedExtent(AreaKey kind) const;
    void SetFixedExtent(AreaKey kind, float dip);

    // 面板显隐：返回存储树是否真的变了。关掉正在最大化的区域时一并退出最大化。
    bool SetVisible(AreaKey kind, bool visible);
    bool ToggleVisible(AreaKey kind) { return SetVisible(kind, !Visible(kind)); }

    // ---- 最大化 ----
    bool CanMaximize(AreaKey kind) const;
    AreaKey Maximized() const noexcept { return m_maximized; }
    void SetMaximized(AreaKey kind) noexcept { m_maximized = kind; }
    void ClearMaximized() noexcept { m_maximized = m_policy.root; }
    // 切换最大化；目标被隐藏时先按策略插回。
    void ToggleMaximized(AreaKey kind);

    // 展示用树：修复损坏的存储树、升级标题栏高度、把最大化子树换进主体。
    LayoutNode BuildDisplayTree();

    // ---- 分割 ----
    AreaKey NextHiddenPanel() const;
    bool Split(AreaKey target, SplitAxis axis, AreaKey added);

    // ---- 几何挂接 ----
    // 布局重建后调用：分割条、停靠会话与滚动模型都借用这一份根区域与主题。
    void Attach(Area& root, const Theme& theme, float scale);
    const Area* Root() const noexcept { return m_root; }

    // ---- 分割条会话 ----
    Splitter& SplitterSession() noexcept { return m_splitter; }
    const Splitter& SplitterSession() const noexcept { return m_splitter; }
    void BeginSplitterDrag(const SplitHandle& handle);
    void UpdateSplitterDrag();
    // 松手：committed 为假时把存储树恢复到拖动前。
    void EndSplitterDrag(bool committed);
    // 把 Area 上拖动后的尺寸写回存储树。
    void CapturePanelSizes();

    // ---- 停靠重排（PanelDock 会话）----
    AreaKey TitleAt(float x, float y) const { return m_dock.TitleAt(x, y); }
    bool TitleDoubleClicked(AreaKey source, float x, float y, uint32_t messageTime)
    {
        return m_dock.TitleDoubleClicked(source, x, y, messageTime);
    }
    bool BeginDockDrag(AreaKey source, float x, float y, float thresholdPx)
    {
        return m_dock.Begin(source, x, y, thresholdPx);
    }
    bool MoveDockDrag(float x, float y) { return m_dock.Move(x, y); }
    bool EndDockDrag(bool commit);
    void CancelDockDrag() noexcept { m_dock.Cancel(); }
    bool DockActive() const noexcept { return m_dock.Active(); }
    bool DockDragging() const noexcept { return m_dock.Dragging(); }
    AreaKey DockSource() const noexcept { return m_dock.Source(); }
    const ui::DockTarget& DockTarget() const noexcept { return m_dock.Target(); }
    ui::DockTarget ResolveDock(float x, float y, AreaKey source) const
    {
        return m_dock.Resolve(x, y, source);
    }
    void DrawDockOverlay(gfx::IRenderer& renderer, gfx::ITextRenderer& text,
                         const Theme& theme, float scale, const gfx::Rect& client) const;

    // ---- 面板滚动 ----
    ScrollablePanel* ScrollPanelOf(AreaKey kind) const;
    ScrollView& ScrollOf(AreaKey kind);
    bool LayoutPanelScroll(AreaKey kind);
    void LayoutPanelScrolls();
    void ScrollPanelBy(AreaKey kind, float delta);
    void BeginPanelScrollDrag(AreaKey kind, int x, int y);
    void UpdatePanelScrollDrag(AreaKey kind, int x, int y);
    void EndPanelScrollDrag(AreaKey kind);
    void EndAllPanelScrollDrags();
    bool FindScrollPanel(WidgetId id, AreaKey* out) const;
    bool FindDraggingScrollPanel(AreaKey* out) const;
    bool AnyPanelScrollDragging() const;
    // 按坐标命中可滚动面板并滚轮滚动；没有命中时返回 false。
    bool ScrollPanelAt(float x, float y, float wheelSteps);

private:
    void RequestInvalidate() const;

    LayoutPolicy m_policy;
    LayoutCallbacks m_callbacks;

    LayoutNode m_tree;
    AreaKey m_maximized = kNoAreaKey;
    PanelDock m_dock;
    Splitter m_splitter;

    const Area* m_root = nullptr;
    const Theme* m_theme = nullptr;
    float m_scale = 1.0f;
    WidgetTree* m_widgets = nullptr;

    // 分割条拖动前的存储树：取消时原样放回。
    LayoutNode m_treeBeforeDrag;
};

} // namespace ui
