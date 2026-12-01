#include "ui/LayoutHost.h"

#include "ui/Panel.h"
#include "ui/Theme.h"
#include "ui/WidgetTree.h"

#include <algorithm>

namespace ui
{

void LayoutHost::Configure(LayoutPolicy policy, LayoutCallbacks callbacks)
{
    m_policy = std::move(policy);
    m_callbacks = std::move(callbacks);
    m_maximized = m_policy.root;

    // 拖动规则只在这里接一次：哪些区域能拖、哪一块不能被覆盖，都是应用的清单。
    m_dock.SetAreaRules([this](AreaKey key) { return m_policy.isPanel && m_policy.isPanel(key); },
                        m_policy.canvas);
    m_dock.SetNameProvider(
        [this](AreaKey key) { return m_policy.name ? m_policy.name(key) : std::wstring{}; });

    m_splitter.Configure({
        [this](const SplitHandle& handle) { BeginSplitterDrag(handle); },
        [this]() { UpdateSplitterDrag(); },
        [this](bool committed) { EndSplitterDrag(committed); },
        [this]() { RequestInvalidate(); },
    });
}

void LayoutHost::Reset()
{
    if (m_policy.defaultLayout)
    {
        m_tree = m_policy.defaultLayout();
    }
    m_maximized = m_policy.root;
}

float LayoutHost::FixedExtent(AreaKey kind) const
{
    const LayoutNode* node = FindNode(m_tree, kind);
    return node != nullptr ? node->fixed : 0.0f;
}

void LayoutHost::SetFixedExtent(AreaKey kind, float dip)
{
    if (LayoutNode* node = FindNode(m_tree, kind))
    {
        node->fixed = std::max(dip, 0.0f);
    }
}

bool LayoutHost::SetVisible(AreaKey kind, bool visible)
{
    if (!m_policy.isPanel || !m_policy.isPanel(kind) || Visible(kind) == visible)
    {
        return false;
    }
    bool changed = false;
    if (visible)
    {
        changed = m_policy.insertDefault && m_policy.insertDefault(m_tree, kind);
    }
    else
    {
        changed = m_policy.removeLeaf && m_policy.removeLeaf(m_tree, kind, m_policy.canvas);
    }
    if (!changed)
    {
        return false;
    }
    // 关掉的区域如果正被最大化（含侧栏整体），退回正常布局。
    if (!visible && m_maximized != m_policy.root && m_policy.hideCancelsMaximize &&
        m_policy.hideCancelsMaximize(m_maximized, kind))
    {
        m_maximized = m_policy.root;
    }
    return true;
}

bool LayoutHost::CanMaximize(AreaKey kind) const
{
    return m_policy.canMaximize && m_policy.canMaximize(kind);
}

void LayoutHost::ToggleMaximized(AreaKey kind)
{
    if (!CanMaximize(kind))
    {
        return;
    }
    if (m_maximized == kind)
    {
        m_maximized = m_policy.root;
        return;
    }
    // 最大化的区域必须出现在布局树上，隐藏的面板先按策略插回。
    if (!Visible(kind) && m_policy.ensureVisibleForMaximize)
    {
        m_policy.ensureVisibleForMaximize(m_tree, kind);
    }
    m_maximized = kind;
}

LayoutNode LayoutHost::BuildDisplayTree()
{
    // 存储树被删空或损坏时回退默认布局，保证画布一定存在。
    if (!ContainsKey(m_tree, m_policy.canvas))
    {
        if (m_policy.defaultLayout)
        {
            m_tree = m_policy.defaultLayout();
        }
    }

    LayoutNode display = m_tree;
    // 标题栏是固定条：旧配置里残留的单行高度在这里统一升级为两行几何。
    if (LayoutNode* header = FindNode(display, m_policy.header))
    {
        header->fixed = m_policy.headerHeight;
    }
    if (m_maximized != m_policy.root)
    {
        const LayoutNode* maximized = FindNode(m_tree, m_maximized);
        LayoutNode* body = FindBody(display, m_policy.canvas);
        if (maximized != nullptr && body != nullptr)
        {
            LayoutNode subtree = *maximized;
            body->children.clear();
            body->children.push_back(std::move(subtree));
        }
        else
        {
            // 目标不在树上（例如被关闭或布局被重置过），静默退回正常布局。
            m_maximized = m_policy.root;
        }
    }
    return display;
}

AreaKey LayoutHost::NextHiddenPanel() const
{
    for (const AreaKey kind : m_policy.hiddenPanelOrder)
    {
        if (!ContainsKey(m_tree, kind))
        {
            return kind;
        }
    }
    return m_policy.root;
}

bool LayoutHost::Split(AreaKey target, SplitAxis axis, AreaKey added)
{
    if (axis == SplitAxis::None ||
        !SplitLeaf(m_tree, target, axis, added,
                   m_policy.styleOf ? m_policy.styleOf(added) : AreaStyle::Panel,
                   m_policy.fixedExtent ? m_policy.fixedExtent(added) : 0.0f, false,
                   m_policy.canvas))
    {
        return false;
    }
    m_maximized = m_policy.root;
    return true;
}

void LayoutHost::Attach(Area& root, const Theme& theme, float scale)
{
    m_root = &root;
    m_theme = &theme;
    m_scale = scale;
    m_splitter.Attach(root);
    // 拖拽读的是刚算好的几何与当前的存储树；换树之后必须重挂。
    m_dock.Attach(&root, &m_tree);
}

void LayoutHost::BeginSplitterDrag(const SplitHandle& handle)
{
    m_treeBeforeDrag = m_tree;
    if (m_callbacks.splitterStarted)
    {
        m_callbacks.splitterStarted(handle);
    }
}

void LayoutHost::UpdateSplitterDrag()
{
    CapturePanelSizes();
    if (m_callbacks.splitterMoved)
    {
        m_callbacks.splitterMoved();
    }
}

void LayoutHost::EndSplitterDrag(bool committed)
{
    if (committed)
    {
        CapturePanelSizes();
    }
    else
    {
        m_tree = m_treeBeforeDrag;
    }
    m_treeBeforeDrag = {};
    if (m_callbacks.splitterFinished)
    {
        m_callbacks.splitterFinished(committed);
    }
}

void LayoutHost::CapturePanelSizes()
{
    if (m_root == nullptr)
    {
        return;
    }
    // 把拖动后的固定尺寸与权重按类型写回布局树；最大化的子树也能对上号。
    StoreSizes(m_tree, *m_root);
}

bool LayoutHost::EndDockDrag(bool commit)
{
    const bool moved = commit && m_dock.Dragging() && m_dock.End(&m_tree);
    // End 无论成败都会结束会话：落点无效时结构不动，松开就是取消。
    m_dock.Cancel();
    return moved;
}

void LayoutHost::DrawDockOverlay(gfx::UiRenderer& renderer, gfx::TextRenderer& text,
                                 const Theme& theme, float scale, const gfx::Rect& client) const
{
    m_dock.Draw(renderer, text, theme, scale, client);
}

ScrollablePanel* LayoutHost::ScrollPanelOf(AreaKey kind) const
{
    if (m_root == nullptr)
    {
        return nullptr;
    }
    const Area* area = m_root->FindKey(kind);
    if (area == nullptr || area->Panel() == nullptr)
    {
        return nullptr;
    }
    // 区域只存 const 视图，滚动状态属于面板自己的可变部分，这里取回可写指针。
    return const_cast<ScrollablePanel*>(
        static_cast<const ScrollablePanel*>(area->Panel()));
}

ScrollView& LayoutHost::ScrollOf(AreaKey kind)
{
    return ScrollPanelOf(kind)->Scroll();
}

bool LayoutHost::LayoutPanelScroll(AreaKey kind)
{
    if (m_root == nullptr || m_theme == nullptr)
    {
        return false;
    }
    const Area* area = m_root->FindKey(kind);
    if (area == nullptr)
    {
        return false;
    }
    ScrollablePanel* target = ScrollPanelOf(kind);
    if (target == nullptr)
    {
        return false;
    }
    // 分帧与滚动范围都由面板自己算，宿主只提供区域几何。
    target->LayoutScroll(area->Bounds(), m_scale, *m_theme);
    return true;
}

void LayoutHost::LayoutPanelScrolls()
{
    for (const AreaKey kind : m_policy.scrollAreas)
    {
        LayoutPanelScroll(kind);
    }
}

void LayoutHost::ScrollPanelBy(AreaKey kind, float delta)
{
    if (!LayoutPanelScroll(kind))
    {
        return;
    }
    ScrollablePanel* target = ScrollPanelOf(kind);
    if (target == nullptr)
    {
        return;
    }
    target->Scroll().ScrollBy(delta);
    target->NotifyScrolled();
    if (m_callbacks.scrolled)
    {
        m_callbacks.scrolled(kind);
    }
    RequestInvalidate();
}

void LayoutHost::BeginPanelScrollDrag(AreaKey kind, int x, int y)
{
    if (!LayoutPanelScroll(kind))
    {
        return;
    }
    ScrollablePanel* target = ScrollPanelOf(kind);
    if (target == nullptr)
    {
        return;
    }
    const WidgetId id = target->ScrollWidget();
    if (m_widgets != nullptr)
    {
        m_widgets->SetFocused(id);
    }
    if (target->Scroll().BeginDrag(static_cast<float>(x), static_cast<float>(y)))
    {
        if (m_widgets != nullptr)
        {
            m_widgets->SetPressed(id);
        }
    }
    RequestInvalidate();
}

void LayoutHost::UpdatePanelScrollDrag(AreaKey kind, int x, int y)
{
    ScrollablePanel* target = ScrollPanelOf(kind);
    if (target == nullptr)
    {
        return;
    }
    target->Scroll().DragTo(static_cast<float>(x), static_cast<float>(y));
    target->NotifyScrolled();
    if (m_callbacks.scrolled)
    {
        m_callbacks.scrolled(kind);
    }
    RequestInvalidate();
}

void LayoutHost::EndPanelScrollDrag(AreaKey kind)
{
    if (ScrollablePanel* target = ScrollPanelOf(kind))
    {
        target->Scroll().EndDrag();
    }
}

void LayoutHost::EndAllPanelScrollDrags()
{
    for (const AreaKey kind : m_policy.scrollAreas)
    {
        EndPanelScrollDrag(kind);
    }
}

bool LayoutHost::FindScrollPanel(WidgetId id, AreaKey* out) const
{
    for (const AreaKey kind : m_policy.scrollAreas)
    {
        const ScrollablePanel* target = ScrollPanelOf(kind);
        if (target != nullptr && target->ScrollWidget() == id)
        {
            if (out != nullptr)
            {
                *out = kind;
            }
            return true;
        }
    }
    return false;
}

bool LayoutHost::FindDraggingScrollPanel(AreaKey* out) const
{
    for (const AreaKey kind : m_policy.scrollAreas)
    {
        const ScrollablePanel* target = ScrollPanelOf(kind);
        if (target != nullptr && target->Scroll().IsDragging())
        {
            if (out != nullptr)
            {
                *out = kind;
            }
            return true;
        }
    }
    return false;
}

bool LayoutHost::AnyPanelScrollDragging() const
{
    for (const AreaKey kind : m_policy.scrollAreas)
    {
        const ScrollablePanel* target = ScrollPanelOf(kind);
        if (target != nullptr && target->Scroll().IsDragging())
        {
            return true;
        }
    }
    return false;
}

bool LayoutHost::ScrollPanelAt(float x, float y, float wheelSteps)
{
    if (m_root == nullptr || !m_policy.scrollStep)
    {
        return false;
    }
    for (const AreaKey kind : m_policy.scrollAreas)
    {
        const Area* area = m_root->FindKey(kind);
        if (area == nullptr || !area->Bounds().Contains(x, y))
        {
            continue;
        }
        ScrollPanelBy(kind, -wheelSteps * m_policy.scrollStep(kind, m_scale));
        return true;
    }
    return false;
}

void LayoutHost::RequestInvalidate() const
{
    if (m_callbacks.invalidate)
    {
        m_callbacks.invalidate();
    }
}

} // namespace ui
