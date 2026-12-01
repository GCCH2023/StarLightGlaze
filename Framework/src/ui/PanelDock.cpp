#include "ui/PanelDock.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/LayoutTree.h"
#include "ui/Theme.h"

#include <algorithm>
#include <format>
#include <vector>

namespace ui
{
namespace
{

// 目标矩形边缘的判定带：按比例取，再用像素上下限夹住。大画布不至于整块都算
// 边缘（想换位时点哪儿都变成停靠），窄条也不会窄到点不中。
constexpr float kEdgeRatio = 0.25f;
constexpr float kEdgeMin = 24.0f;
constexpr float kEdgeMax = 96.0f;
// 跨轴切一半要求目标在另一条轴上够宽：几十像素宽的图标列切两半只会得到两条
// 细缝，那里"停到上下方"没有意义，退回沿容器轴换位。判据是几何而不是区域
// 类型——同一个类型既可能是窄列也可能是一整块面板。
constexpr float kMinCrossSpan = 96.0f;
constexpr float kLabelOffsetX = 16.0f;
constexpr float kLabelOffsetY = 22.0f;
constexpr float kLabelPadX = 8.0f;
constexpr float kLabelPadY = 5.0f;

void CollectLeaves(const Area& area, std::vector<const Area*>& out)
{
    if (area.ChildCount() == 0)
    {
        out.push_back(&area);
        return;
    }
    for (int i = 0; i < area.ChildCount(); ++i)
    {
        if (const Area* child = area.ChildAt(i))
        {
            CollectLeaves(*child, out);
        }
    }
}

const Area* LeafAt(const Area& area, float x, float y)
{
    if (area.ChildCount() == 0)
    {
        return area.Bounds().Contains(x, y) ? &area : nullptr;
    }
    for (int i = 0; i < area.ChildCount(); ++i)
    {
        const Area* child = area.ChildAt(i);
        if (child != nullptr && child->Bounds().Contains(x, y))
        {
            if (const Area* found = LeafAt(*child, x, y))
            {
                return found;
            }
        }
    }
    return nullptr;
}

float SafeScale(float scale)
{
    return scale > 0.0f ? scale : 1.0f;
}

// 目标所在的容器：它沿落点轴的可用长度决定新面板最多能占多少。Area 没有反向
// 指针，只能按类型递归找父节点。
const Area* ParentOf(const Area& node, AreaKey kind)
{
    for (int i = 0; i < node.ChildCount(); ++i)
    {
        const Area* child = node.ChildAt(i);
        if (child == nullptr)
        {
            continue;
        }
        if (child->Key() == kind && child->ChildCount() == 0)
        {
            return &node;
        }
        if (const Area* found = ParentOf(*child, kind))
        {
            return found;
        }
    }
    return nullptr;
}

} // namespace

void PanelDock::Attach(const Area* root, const LayoutNode* layout) noexcept
{
    m_root = root;
    m_layout = layout;
    m_titleClickKind = kNoAreaKey;
    m_titleClickTime = 0;
    m_titleClickPoint = {};
    // 结构已经换掉了：旧会话里的源面板可能早就不在树上，留着只会让
    // "拖到一半窗口变了"变成一次对不上号的重排。
    if (m_source != kNoAreaKey && (m_root == nullptr || FindNode(*m_layout, m_source) == nullptr))
    {
        Cancel();
    }
}

std::wstring PanelDock::NameOf(AreaKey key) const
{
    if (m_names)
    {
        return m_names(key);
    }
    // 没有名字提供者时只给出键值：框架不认识任何区域名。
    return std::format(L"#{}", key);
}

AreaKey PanelDock::TitleAt(float x, float y) const
{
    if (m_root == nullptr)
    {
        return kNoAreaKey;
    }
    std::vector<const Area*> leaves;
    CollectLeaves(*m_root, leaves);
    for (const Area* leaf : leaves)
    {
        if (m_movable && !m_movable(leaf->Key()))
        {
            continue;
        }
        const gfx::Rect& header = leaf->Frame().header;
        if (!header.IsEmpty() && header.Contains(x, y))
        {
            return leaf->Key();
        }
    }
    return kNoAreaKey;
}

bool PanelDock::TitleDoubleClicked(AreaKey source, float x, float y, uint32_t messageTime)
{
    if (source == kNoAreaKey)
    {
        m_titleClickKind = kNoAreaKey;
        return false;
    }
    const bool doubleClick =
        m_titleClickKind == source && messageTime - m_titleClickTime <= m_doubleClickTime &&
        std::abs(x - static_cast<float>(m_titleClickPoint.x)) <= m_doubleClickSpanX &&
        std::abs(y - static_cast<float>(m_titleClickPoint.y)) <= m_doubleClickSpanY;
    m_titleClickKind = doubleClick ? kNoAreaKey : source;
    m_titleClickTime = messageTime;
    m_titleClickPoint = { static_cast<int>(x), static_cast<int>(y) };
    return doubleClick;
}

DockTarget PanelDock::ResolveIn(const gfx::Rect& bounds, float x, float y, SplitAxis parentAxis,
                                float scale)
{
    DockTarget target;
    if (bounds.IsEmpty())
    {
        return target;
    }

    const float s = SafeScale(scale);
    const float px = std::clamp(x, bounds.left, bounds.right);
    const float py = std::clamp(y, bounds.top, bounds.bottom);
    const float centerX = (bounds.left + bounds.right) * 0.5f;
    const float centerY = (bounds.top + bounds.bottom) * 0.5f;
    const float edgeX =
        std::clamp(bounds.Width() * kEdgeRatio, kEdgeMin * s, kEdgeMax * s);
    const float edgeY =
        std::clamp(bounds.Height() * kEdgeRatio, kEdgeMin * s, kEdgeMax * s);

    // 没有容器的轴可用时，按矩形自身的长边方向判断：长边方向换位通常就是
    // 用户想要的，短边方向切一半等于把这块面板拦腰截断。
    const SplitAxis fallbackAxis =
        parentAxis != SplitAxis::None
            ? parentAxis
            : (bounds.Width() >= bounds.Height() ? SplitAxis::Horizontal : SplitAxis::Vertical);
    const bool fallbackBefore =
        fallbackAxis == SplitAxis::Horizontal ? px < centerX : py < centerY;

    // 先看是不是贴着某条边：贴边意味着"停在这一侧"，轴向由这条边决定。
    SplitAxis axis = SplitAxis::None;
    bool before = false;
    if (px - bounds.left <= edgeX)
    {
        axis = SplitAxis::Horizontal;
        before = true;
    }
    else if (bounds.right - px <= edgeX)
    {
        axis = SplitAxis::Horizontal;
        before = false;
    }
    else if (py - bounds.top <= edgeY)
    {
        axis = SplitAxis::Vertical;
        before = true;
    }
    else if (bounds.bottom - py <= edgeY)
    {
        axis = SplitAxis::Vertical;
        before = false;
    }

    if (axis == SplitAxis::None)
    {
        // 中心区：只能沿目标所在容器的轴换位，否则会凭空多出一层同样方向的分割。
        axis = fallbackAxis;
        before = fallbackBefore;
    }
    else if (parentAxis != SplitAxis::None && axis != parentAxis)
    {
        // 跨轴停靠要切出一条垂直于原方向的边界，目标在另一条轴上必须够宽。
        const float crossSpan =
            axis == SplitAxis::Horizontal ? bounds.Height() : bounds.Width();
        if (crossSpan < kMinCrossSpan * s)
        {
            axis = fallbackAxis;
            before = fallbackBefore;
        }
    }

    target.axis = axis;
    target.before = before;
    return target;
}

DockTarget PanelDock::Resolve(float x, float y, AreaKey source) const
{
    DockTarget target;
    if (m_root == nullptr || m_layout == nullptr)
    {
        return target;
    }

    const Area* hit = LeafAt(*m_root, x, y);
    if (hit == nullptr)
    {
        return target;
    }
    const AreaKey kind = hit->Key();
    // 源面板自身不是落点（拖回原处等于取消），固定条也不是落点。
    if (kind == source || kind == kNoAreaKey)
    {
        return target;
    }
    if (m_movable && !m_movable(kind) && kind != m_bodyArea)
    {
        return target;
    }

    target = ResolveIn(hit->Bounds(), x, y, SiblingAxis(*m_layout, kind), m_root->Scale());
    // 先判轴再补 kind：Valid() 同时看两者，拿它当"要不要填 kind"的条件会永远为假。
    if (target.axis == SplitAxis::None)
    {
        return DockTarget{};
    }
    target.kind = kind;
    return target;
}

bool PanelDock::Begin(AreaKey source, float x, float y, float thresholdPx)
{
    Cancel();
    if (source == kNoAreaKey || m_root == nullptr || m_layout == nullptr)
    {
        return false;
    }
    // 结构里没有这个面板就什么也改不了：与其让用户拖一路最后无事发生，
    // 不如这一次按下就当普通点击。
    if (FindNode(*m_layout, source) == nullptr)
    {
        return false;
    }

    m_drag.Begin(DragKind::PanelTitle, x, y, thresholdPx);
    m_source = source;
    m_target = DockTarget{};
    // 记下此刻的实测尺寸（DIP）：松手后按落点轴沿用，面板换了邻居也不改大小。
    if (const Area* self = m_root->FindKey(source))
    {
        const float s = SafeScale(m_root->Scale());
        m_sourceWidth = self->Bounds().Width() / s;
        m_sourceHeight = self->Bounds().Height() / s;
    }
    return true;
}

bool PanelDock::Move(float x, float y)
{
    if (!Active())
    {
        return false;
    }
    m_drag.Update(x, y);
    if (!m_drag.IsDragging())
    {
        return false;
    }

    const DockTarget next = Resolve(x, y, m_source);
    if (next == m_target)
    {
        return false;
    }
    m_target = next;
    return true;
}

bool PanelDock::End(LayoutNode* layout)
{
    const bool dragging = Dragging();
    const AreaKey source = m_source;
    const DockTarget target = m_target;
    // 尺寸要在 Cancel 之前量：落点是按"这块面板现在多大"算的，不是按它原来的固定值。
    const float extent = TargetExtent();
    Cancel();

    if (!dragging || layout == nullptr || !target.Valid())
    {
        return false;
    }
    return MoveToEdge(*layout, source, target.kind, target.axis, target.before, extent, m_bodyArea);
}

float PanelDock::TargetExtent() const
{
    if (m_root == nullptr || !m_target.Valid())
    {
        return 0.0f;
    }
    const bool horizontal = m_target.axis == SplitAxis::Horizontal;
    const float measured = horizontal ? m_sourceWidth : m_sourceHeight;
    if (measured <= 0.0f)
    {
        return 0.0f;
    }

    // 上限就是"平分"：新槽位只该比平分小，不能更多地侵占目标。把一块占满整列的
    // 面板拖到另一条轴时，不夹住会把目标挤成 0——那时界面看着像"面板盖住了画布"。
    const Area* container = ParentOf(*m_root, m_target.kind);
    if (container == nullptr)
    {
        return measured;
    }
    const float s = SafeScale(m_root->Scale());
    const float span =
        (horizontal ? container->Bounds().Width() : container->Bounds().Height()) / s;
    if (span <= 0.0f)
    {
        return measured;
    }
    return std::min(measured, span * 0.5f);
}

void PanelDock::Cancel() noexcept
{
    m_drag.End();
    m_source = kNoAreaKey;
    m_target = DockTarget{};
    m_sourceWidth = 0.0f;
    m_sourceHeight = 0.0f;
}

void PanelDock::Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const Theme& theme,
                     float scale, const gfx::Rect& client) const
{
    if (!Dragging() || m_root == nullptr)
    {
        return;
    }

    const float s = SafeScale(scale);
    const float radius = 3.0f * s;
    const float stroke = std::max(1.0f, s);

    // 源面板描得淡一点：拖的是哪一块要能一眼看出来，不然只是"有个东西在动"。
    if (const Area* source = m_root->FindKey(m_source))
    {
        gfx::Color outline = theme.accent;
        outline.a *= 0.5f;
        renderer.StrokeRoundedRect(source->Bounds(), radius, stroke, outline);
    }

    const Area* target =
        m_target.Valid() ? m_root->FindKey(m_target.kind) : nullptr;
    if (target != nullptr)
    {
        // 只高亮实际会落下去的那一半：横轴左右分，纵轴上下分。
        DropIndicator indicator;
        indicator.SetDockRegion(target->Bounds(),
                                m_target.axis == SplitAxis::Horizontal, m_target.before, s);
        indicator.Draw(renderer, theme);
    }

    // 跟随指针的标签：说明谁会被放到哪里；没落在有效区域时提示松开即取消。
    std::wstring label = NameOf(m_source);
    if (m_target.Valid())
    {
        const bool horizontal = m_target.axis == SplitAxis::Horizontal;
        label = std::format(L"{} → {}{}", label, NameOf(m_target.kind),
                            horizontal ? (m_target.before ? L"左侧" : L"右侧")
                                       : (m_target.before ? L"上方" : L"下方"));
    }
    else
    {
        label += L" → 松开取消";
    }

    gfx::TextStyle style = theme.captionStyle;
    style.color = theme.textPrimary;
    const float padX = kLabelPadX * s;
    const float padY = kLabelPadY * s;
    const float width = text.MeasureWidth(label, style) + padX * 2.0f;
    const float height = text.LineHeight(style) + padY * 2.0f;

    float left = m_drag.CurrentX() + kLabelOffsetX * s;
    float top = m_drag.CurrentY() + kLabelOffsetY * s;
    left = std::clamp(left, client.left, std::max(client.left, client.right - width));
    top = std::clamp(top, client.top, std::max(client.top, client.bottom - height));

    const gfx::Rect box{ left, top, left + width, top + height };
    renderer.FillRoundedRect(
        { box.left - s, box.top - s, box.right + s, box.bottom + s }, radius + s,
        { 0.0f, 0.0f, 0.0f, 0.35f });
    renderer.FillRoundedRect(box, radius, theme.menuBackground);
    renderer.StrokeRoundedRect(box, radius, stroke, theme.border);
    text.DrawTextLeft(renderer, box, padX, label, style);
}

} // namespace ui
