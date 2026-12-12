#include "ui/Area.h"

#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "ui/Control.h"
#include "ui/ControlDraw.h"
#include "ui/ExtentAllocator.h"
#include "ui/LayoutMetrics.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ui
{

std::unique_ptr<Area> Area::MakeLeaf(AreaStyle style, AreaKey key, std::wstring title,
                                     float fixedExtent)
{
    auto area = std::make_unique<Area>();
    area->m_style = style;
    area->m_key = key;
    area->m_title = std::move(title);
    area->m_fixedExtent = fixedExtent;
    return area;
}

std::unique_ptr<Area> Area::MakeSplit(SplitAxis axis,
                                      std::vector<std::unique_ptr<Area>> children,
                                      std::vector<float> weights, float fixedExtent,
                                      AreaStyle style, AreaKey key)
{
    auto area = std::make_unique<Area>();
    area->m_style = style;
    area->m_key = key;
    area->m_axis = axis;
    area->m_fixedExtent = fixedExtent;
    area->m_children = std::move(children);
    if (weights.size() == area->m_children.size())
    {
        area->m_weights = std::move(weights);
    }
    else
    {
        area->m_weights.assign(area->m_children.size(), 1.0f);
    }
    return area;
}

float Area::Weight(size_t index) const noexcept
{
    if (index >= m_weights.size())
    {
        return 1.0f;
    }
    return m_weights[index] > 0.0f ? m_weights[index] : 1.0f;
}

float Area::MinAlong(SplitAxis axis) const
{
    const float own = std::max(m_minExtent, 0.0f);
    if (m_children.empty() || m_axis == SplitAxis::None)
    {
        return own;
    }
    if (m_axis != axis)
    {
        // 与父容器不同轴：这条边长由所有子项共同使用，取它们里面最大的那个当底线。
        // 例：侧栏是竖直分割，宽度由属性面板与图层面板共享，谁的最小宽度最大听谁的。
        float shared = 0.0f;
        for (const auto& child : m_children)
        {
            shared = std::max(shared, child->MinAlong(axis));
        }
        return std::max(own, shared);
    }
    // 与父容器同轴：子项沿这条轴依次排开，长度就是它们的和。
    float sum = 0.0f;
    for (const auto& child : m_children)
    {
        sum += child->MinAlong(axis);
    }
    return std::max(own, sum);
}

float Area::FlexibleSlack(float scale) const
{
    if (m_children.empty() || m_axis == SplitAxis::None || scale <= 0.0f)
    {
        return 0.0f;
    }
    float floors = 0.0f;
    bool any = false;
    for (const auto& child : m_children)
    {
        if (child->m_fixedExtent > 0.0f)
        {
            continue;
        }
        floors += child->MinAlong(m_axis);
        any = true;
    }
    if (!any)
    {
        return 0.0f;
    }
    return std::max(0.0f, m_flexibleSpace / scale - floors);
}

void Area::Layout(const gfx::Rect& bounds, float scale, const Theme& theme)
{
    m_bounds = bounds;
    m_scale = scale > 0.0f ? scale : 1.0f;
    m_hitItems.clear();
    m_flexibleSpace = 0.0f;
    m_weightTotal = 0.0f;

    // 面板分帧只依赖自身矩形与缩放，布局期算一次，后续命中与绘制直接用。
    m_panelArea = bounds;
    if (m_panel != nullptr && m_style == AreaStyle::Toolbar)
    {
        // 工具栏内容紧跟在按钮之后：先按同一套规则走一遍按钮，剩下的就是内容区。
        const float buttonSize = layout::kToolbarButton * m_scale;
        const float gap = layout::kToolbarGap * m_scale;
        const float separatorWidth = layout::kToolbarSeparator * m_scale;
        const float limit = bounds.right - layout::kToolbarPadding * m_scale;
        float left = bounds.left + layout::kToolbarPadding * m_scale;
        for (const ToolbarItem& item : m_toolbar)
        {
            if (item.separator)
            {
                left += separatorWidth;
                continue;
            }
            if (left + buttonSize > limit)
            {
                break;
            }
            left += buttonSize + gap;
        }
        m_panelArea = { left, bounds.top, limit, bounds.bottom };
    }
    m_frame = m_panel != nullptr ? m_panel->Measure(m_panelArea, m_scale, theme) : PanelFrame{};
    if (m_panel != nullptr)
    {
        m_panel->SetBounds(m_panelArea);
    }

    if (m_children.empty())
    {
        BuildHitItems(theme);
        return;
    }
    if (m_axis == SplitAxis::None)
    {
        return;
    }

    const bool horizontal = m_axis == SplitAxis::Horizontal;
    const float totalLength = horizontal ? bounds.Width() : bounds.Height();
    const float start = horizontal ? bounds.left : bounds.top;
    const float end = horizontal ? bounds.right : bounds.bottom;

    float fixedTotal = 0.0f;
    float weightTotal = 0.0f;
    for (size_t i = 0; i < m_children.size(); ++i)
    {
        // 固定尺寸收敛到 [自报最小, 自报上限]：
        //   · 上限：布局可能来自配置文件或旧版本，历史遗留的超限值会让面板一开局
        //     就占掉大半屏，而且拖动要从"已经顶死"的状态起步。
        //   · 下限：面板不该因为换过邻居、或被另一条边界挤压，就窄成一条缝——属性
        //     面板里的滑块和数字都要放得下。整窗装不下时才会走下面的按比例压缩。
        if (m_children[i]->m_fixedExtent > 0.0f)
        {
            Area& child = *m_children[i];
            const float floor = child.MinAlong(m_axis);
            const float ceiling =
                child.m_maxExtent > 0.0f ? std::max(floor, child.m_maxExtent) : 1.0e9f;
            child.m_fixedExtent = std::clamp(child.m_fixedExtent, floor, ceiling);
        }

        const float fixedExtent = m_children[i]->m_fixedExtent;
        if (fixedExtent > 0.0f)
        {
            fixedTotal += fixedExtent * m_scale;
        }
        else
        {
            weightTotal += Weight(i);
        }
    }

    // 固定项总和超出容器时按比例压缩：先给弹性项留出它们的最小尺寸，
    // 剩下的再按原比例分给固定项，否则窄窗口里固定面板会把弹性面板整个挤没。
    //
    // 判据不是"固定项超过容器"，而是"固定项超过容器留给弹性项的那部分"：
    // 固定项本身都还在最小尺寸之上、但加起来已经把画布压到自己最小值以下时，
    // 同样要从固定项的富余里扣——否则拖宽工具列会直接把画布压成一条缝。
    float shrink = 1.0f;
    if (fixedTotal > 0.0f)
    {
        float reserve = 0.0f;
        for (const auto& child : m_children)
        {
            if (child->m_fixedExtent <= 0.0f)
            {
                reserve += std::max(child->m_minExtent, 0.0f) * m_scale;
            }
        }
        const float budget = std::max(totalLength - reserve, 0.0f);
        if (fixedTotal > budget)
        {
            shrink = std::clamp(budget / fixedTotal, 0.0f, 1.0f);
        }
    }

    const float flexibleSpace = std::max(totalLength - fixedTotal * shrink, 0.0f);
    m_flexibleSpace = flexibleSpace;
    m_weightTotal = weightTotal;

    // 先按既有规则算出每项的期望长度，再统一量化到整设备像素。
    // 量化用最大余数法，保证各项之和精确等于可用像素数，
    // 相邻面板的边界不会因浮点累加错开一像素。
    std::vector<float> desired;
    desired.reserve(m_children.size());
    for (size_t i = 0; i < m_children.size(); ++i)
    {
        const float fixedExtent = m_children[i]->m_fixedExtent;
        float extent = 0.0f;
        if (fixedExtent > 0.0f)
        {
            extent = fixedExtent * m_scale * shrink;
        }
        else if (weightTotal > 0.0f)
        {
            extent = flexibleSpace * Weight(i) / weightTotal;
        }
        desired.push_back(std::max(extent, 0.0f));
    }
    const int totalPixels = std::max(0, static_cast<int>(std::lround(totalLength)));
    // 期望长度全为零时保持原行为：除最后一项外都不占空间，不触发等权退让。
    const bool hasDesired = std::any_of(desired.begin(), desired.end(),
                                        [](float extent) { return extent > 0.0f; });
    const std::vector<int> snapped = hasDesired
        ? SnapExtentsToPixels(desired, totalPixels)
        : std::vector<int>(desired.size(), 0);

    float cursor = start;
    for (size_t i = 0; i < m_children.size(); ++i)
    {
        float extent = static_cast<float>(snapped[i]);
        if (i + 1 == m_children.size())
        {
            // 最后一项吸收容器长度与整像素数之间不足一像素的舍入残差。
            extent = std::max(end - cursor, 0.0f);
        }
        cursor = std::min(cursor, end);

        gfx::Rect childBounds;
        if (horizontal)
        {
            childBounds = { cursor, bounds.top, std::min(cursor + extent, end), bounds.bottom };
        }
        else
        {
            childBounds = { bounds.left, cursor, bounds.right, std::min(cursor + extent, end) };
        }

        m_children[i]->Layout(childBounds, m_scale, theme);
        cursor += extent;
    }
}

Area* Area::Resolve(const SplitPath& path)
{
    Area* node = this;
    for (const size_t index : path)
    {
        if (index >= node->m_children.size())
        {
            return nullptr;
        }
        node = node->m_children[index].get();
    }
    return node;
}

const Area* Area::Resolve(const SplitPath& path) const
{
    const Area* node = this;
    for (const size_t index : path)
    {
        if (index >= node->m_children.size())
        {
            return nullptr;
        }
        node = node->m_children[index].get();
    }
    return node;
}

const Area* Area::ChildAt(int index) const
{
    if (index < 0 || index >= ChildCount())
    {
        return nullptr;
    }
    return m_children[static_cast<size_t>(index)].get();
}

float Area::ChildWeight(int index) const noexcept
{
    if (index < 0)
    {
        return 1.0f;
    }
    return Weight(static_cast<size_t>(index));
}

bool Area::HitSplitter(float x, float y, float grab, SplitHandle* handle) const
{
    if (m_children.empty() || m_axis == SplitAxis::None)
    {
        return false;
    }

    if (m_splittersEnabled)
    {
        const bool horizontal = m_axis == SplitAxis::Horizontal;
        const float across = horizontal ? x : y;
        const float along = horizontal ? y : x;
        const float alongBegin = horizontal ? m_bounds.top : m_bounds.left;
        const float alongEnd = horizontal ? m_bounds.bottom : m_bounds.right;

        for (int index = 0; index + 1 < ChildCount(); ++index)
        {
            const gfx::Rect& first = m_children[static_cast<size_t>(index)]->m_bounds;
            const gfx::Rect& second = m_children[static_cast<size_t>(index) + 1]->m_bounds;
            if (first.IsEmpty() || second.IsEmpty())
            {
                continue;
            }
            // 相邻项必须在轴向紧贴，中间留有空隙的不算同一条边界。
            const float gap =
                horizontal ? second.left - first.right : second.top - first.bottom;
            if (std::abs(gap) > 0.5f)
            {
                continue;
            }
            const float edge = horizontal ? first.right : first.bottom;
            if (std::abs(across - edge) > grab || along < alongBegin || along > alongEnd)
            {
                continue;
            }
            // 路径由各层父节点在回溯时补全，这里只记录边界序号。
            if (handle != nullptr)
            {
                handle->boundary = index;
            }
            return true;
        }
    }

    for (size_t index = 0; index < m_children.size(); ++index)
    {
        if (m_children[index]->HitSplitter(x, y, grab, handle))
        {
            if (handle != nullptr)
            {
                handle->path.insert(handle->path.begin(), index);
            }
            return true;
        }
    }
    return false;
}

void Area::MoveBoundary(int boundary, float deltaPx, float minPx)
{
    if (boundary < 0 || boundary + 1 >= ChildCount())
    {
        return;
    }

    Area& first = *m_children[static_cast<size_t>(boundary)];
    Area& second = *m_children[static_cast<size_t>(boundary) + 1];
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    const float baseMin = minPx / scale;
    const float deltaDip = deltaPx / scale;
    // 每一侧取该方向上的实际最小长度；分割节点没有自报值时退回通用兜底。
    const float firstFloor = first.MinAlong(m_axis);
    const float secondFloor = second.MinAlong(m_axis);
    const float firstMin = std::max(baseMin, firstFloor);
    const float secondMin = std::max(baseMin, secondFloor);
    // 被拖动的那一侧用自报值：工具列这类窄条本来就比通用兜底小，
    // 不能再被通用值顶回 96。
    const float firstOwnMin = firstFloor > 0.0f ? firstFloor : baseMin;
    const float secondOwnMin = secondFloor > 0.0f ? secondFloor : baseMin;

    const bool firstFixed = first.m_fixedExtent > 0.0f;
    const bool secondFixed = second.m_fixedExtent > 0.0f;

    if (firstFixed && secondFixed)
    {
        // 两侧都是固定尺寸时，这条边界有两种含义，交易方式必须分开：
        //
        //   · 同级面板（两侧都是叶子，例如把图层拖到属性左侧形成的“图层|属性”）：
        //     这条线就在两块面板之间，拖它就是重新分配这两块的尺寸——一方变宽、
        //     另一方等量变窄，画布不参与。若按“只改被拖侧、从弹性项扣”处理，
        //     用户往右拖会看到图层面板吃掉画布、属性面板纹丝不动，像是拖错了东西。
        //   · 跨层边界（一侧是分割容器，例如“工具列|侧栏”）：容器宽度由它内部
        //     各面板共同使用，改它等于改一整列，需求只能从弹性项（画布）让出。
        //     这里若两侧交易，拖宽工具列就会把属性面板压成一条缝，而画布明明有
        //     一大片富余却纹丝不动。
        //
        // 上下限一律用区域自报值：工具列这类窄条本来就比通用兜底小（44 < 96），
        // 拿通用值兜底会让它永远回不到原来的宽度。
        const float firstOwnMax =
            first.m_maxExtent > 0.0f ? std::max(firstOwnMin, first.m_maxExtent) : 1.0e9f;
        const float secondOwnMax =
            second.m_maxExtent > 0.0f ? std::max(secondOwnMin, second.m_maxExtent) : 1.0e9f;
        const bool siblingPanels = first.ChildCount() == 0 && second.ChildCount() == 0;
        const float slack = FlexibleSlack(scale);
        bool hasFlexible = false;
        for (const auto& child : m_children)
        {
            if (child->m_fixedExtent <= 0.0f)
            {
                hasFlexible = true;
                break;
            }
        }
        if (!siblingPanels && hasFlexible)
        {
            // 跨层：被拖侧能长多长 = 自身上限，以及弹性项还肯让出多少。
            // 富余用尽（弹性项已经到最小）时不能再往前长——也不能顺势切到"两侧交易"，
            // 那会变成拖动工具列却把旁边的属性面板压窄。
            // 往回缩永远允许：弹性项本来就会把空间拿回去，不需要先有富余。
            const float maxFirst =
                deltaDip > 0.0f ? std::min(firstOwnMax, first.m_fixedExtent + std::max(slack, 0.0f))
                                : firstOwnMax;
            first.m_fixedExtent =
                std::clamp(first.m_fixedExtent + deltaDip, firstOwnMin, maxFirst);
            return;
        }

        // 同级面板（或容器里根本没有弹性项）：两侧交易，总和不变。
        const float grow = std::max(
            0.0f, std::min(second.m_fixedExtent - secondOwnMin, firstOwnMax - first.m_fixedExtent));
        const float shrink = std::max(
            0.0f, std::min(first.m_fixedExtent - firstOwnMin, secondOwnMax - second.m_fixedExtent));
        const float step = std::clamp(deltaDip, -shrink, grow);
        first.m_fixedExtent += step;
        second.m_fixedExtent -= step;
        return;
    }
    if (firstFixed)
    {
        // 弹性邻居至少保留它自己的最小尺寸，别用通用兜底——画布的最小值比通用值大得多。
        const float available = m_flexibleSpace / scale + first.m_fixedExtent;
        float maxFirst = std::max(firstOwnMin, available - secondMin);
        if (first.m_maxExtent > 0.0f)
        {
            maxFirst = std::min(maxFirst, std::max(firstOwnMin, first.m_maxExtent));
        }
        first.m_fixedExtent = std::clamp(first.m_fixedExtent + deltaDip, firstOwnMin, maxFirst);
        return;
    }
    if (secondFixed)
    {
        const float available = m_flexibleSpace / scale + second.m_fixedExtent;
        float maxSecond = std::max(secondOwnMin, available - firstMin);
        if (second.m_maxExtent > 0.0f)
        {
            maxSecond = std::min(maxSecond, std::max(secondOwnMin, second.m_maxExtent));
        }
        second.m_fixedExtent =
            std::clamp(second.m_fixedExtent - deltaDip, secondOwnMin, maxSecond);
        return;
    }

    // 两侧都弹性：按“上次布局每单位权重对应的像素”把位移换算成权重变化。
    if (m_flexibleSpace <= 0.0f || m_weightTotal <= 0.0f ||
        m_weights.size() != m_children.size())
    {
        return;
    }
    const float perWeight = m_flexibleSpace / m_weightTotal;
    if (perWeight <= 0.0f)
    {
        return;
    }

    const size_t firstIndex = static_cast<size_t>(boundary);
    const float firstWeight = Weight(firstIndex);
    const float secondWeight = Weight(firstIndex + 1);
    const float low = firstMin * scale / perWeight - firstWeight;
    const float high = secondWeight - secondMin * scale / perWeight;
    if (low >= high)
    {
        return;
    }
    const float shift = std::clamp(deltaPx / perWeight, low, high);
    m_weights[firstIndex] = firstWeight + shift;
    m_weights[firstIndex + 1] = secondWeight - shift;
}

void Area::BuildHitItems(const Theme& theme)
{
    const float scale = m_scale;
    const float padding = theme.padding * scale;

    switch (m_style)
    {
    case AreaStyle::Header:
    {
        const layout::HeaderBands bands = layout::HeaderBandsFor(m_bounds, scale, padding);
        const float itemWidth = layout::kMenuWidth * scale;
        const float itemHeight = layout::kMenuHeight * scale;
        const float gap = layout::kMenuGap * scale;
        // 菜单整排放在第二行，从左侧内边距开始；右端只避开面板内边距。
        const float left = bands.menuRow.left + padding;
        const float top =
            bands.menuRow.top + (bands.menuRow.Height() - itemHeight) * 0.5f;
        const float limit = bands.menuRow.right - padding;
        const float buttonWidth = layout::kWindowButton * scale;
        // 窗口按钮只占第一行，不与菜单共享命中区域。
        const float buttonsLeft = bands.titleRow.right - buttonWidth * 3.0f;

        const int menuCount = static_cast<int>(m_menuTitles.size());
        for (int index = 0; index < menuCount; ++index)
        {
            const float itemLeft = left + static_cast<float>(index) * (itemWidth + gap);
            const float itemRight = std::min(itemLeft + itemWidth, limit);
            if (itemRight <= itemLeft)
            {
                break;
            }
            m_hitItems.push_back({
                { itemLeft, top, itemRight, top + itemHeight },
                kMenuButtonBase + static_cast<WidgetId>(index),
            });
        }

        for (int index = 0; index < 3; ++index)
        {
            const float buttonLeft = buttonsLeft + static_cast<float>(index) * buttonWidth;
            m_hitItems.push_back({
                { buttonLeft, bands.titleRow.top, buttonLeft + buttonWidth,
                  bands.titleRow.bottom },
                kWindowMinimize + static_cast<WidgetId>(index),
            });
        }
        break;
    }
    case AreaStyle::Toolbar:
    {
        const float buttonSize = layout::kToolbarButton * scale;
        const float gap = layout::kToolbarGap * scale;
        const float separatorWidth = layout::kToolbarSeparator * scale;
        const float top = m_bounds.top + (m_bounds.Height() - buttonSize) * 0.5f;
        const float limit = m_bounds.right - layout::kToolbarPadding * scale;
        float left = m_bounds.left + layout::kToolbarPadding * scale;
        for (const ToolbarItem& item : m_toolbar)
        {
            if (item.separator)
            {
                // 分隔线不参与命中，占位后由绘制阶段画线。
                m_hitItems.push_back({
                    { left, m_bounds.top, left + separatorWidth, m_bounds.bottom },
                    kNoWidget,
                });
                left += separatorWidth;
                continue;
            }
            const gfx::Rect button{ left, top, left + buttonSize, top + buttonSize };
            if (button.right > limit)
            {
                break;
            }
            m_hitItems.push_back({ button, item.id });
            left += buttonSize + gap;
        }
        // 面板内容与按钮共用一张命中表；绘制与命中阶段按工具栏 id 区分。
        if (m_panel != nullptr)
        {
            m_panel->BuildHits(m_panelArea, scale, theme, m_hitItems);
        }
        break;
    }
    case AreaStyle::ToolColumn:
    case AreaStyle::Panel:
    case AreaStyle::StatusBar:
    {
        // 内容项的几何与身份都由宿主决定，这里只把登记结果收进命中表。
        if (m_panel != nullptr)
        {
            m_panel->BuildHits(m_bounds, scale, theme, m_hitItems);
        }
        break;
    }
    default:
        break;
    }
}

void Area::CollectPanelAreas(std::vector<Area*>& out)
{
    if (m_panel != nullptr)
    {
        // 面板只挂在叶子上；先收自己再收子项，与树的绘制顺序一致。
        out.push_back(this);
    }
    for (const std::unique_ptr<Area>& child : m_children)
    {
        child->CollectPanelAreas(out);
    }
}

WidgetId Area::HitTest(float x, float y, const UiState& state) const
{
    if (m_bounds.IsEmpty() || !m_bounds.Contains(x, y))
    {
        return kNoWidget;
    }

    if (m_style == AreaStyle::Toolbar)
    {
        for (auto item = m_hitItems.rbegin(); item != m_hitItems.rend(); ++item)
        {
            if (item->id == kNoWidget || !item->bounds.Contains(x, y))
            {
                continue;
            }
            const ToolbarItem* entry = FindToolbarItem(item->id);
            if (entry == nullptr)
            {
                // 工具栏上的面板内容（如前景/背景色块）不在按钮表里。
                return item->id;
            }
            return entry->enabled ? item->id : kNoWidget;
        }
        return kNoWidget;
    }

    // 叶子只有两种命中来源：宿主面板，或布局期登记的静态命中项。
    if (m_children.empty())
    {
        if (m_panel != nullptr)
        {
            // 滚动条是区域装饰，先于内容认领；内容实现不再各自处理轨道。
            if (m_frame.scrollId != kNoWidget && !m_frame.track.IsEmpty() &&
                m_panel->IsScrollable(state) && m_frame.track.Contains(x, y))
            {
                return m_frame.scrollId;
            }
            return m_panel->HitContent(x, y, state, m_frame, m_hitItems);
        }
        for (auto item = m_hitItems.rbegin(); item != m_hitItems.rend(); ++item)
        {
            if (HitTestItem(*item, x, y, state))
            {
                return item->id;
            }
        }
        return kNoWidget;
    }

    // 子节点按绘制顺序存放，后绘制者在上层；命中必须反向遍历，
    // 否则重叠区域会先落到被遮住的下层区域上。
    for (auto child = m_children.rbegin(); child != m_children.rend(); ++child)
    {
        const WidgetId hit = (*child)->HitTest(x, y, state);
        if (hit != kNoWidget)
        {
            return hit;
        }
    }

    for (auto item = m_hitItems.rbegin(); item != m_hitItems.rend(); ++item)
    {
        if (HitTestItem(*item, x, y, state))
        {
            return item->id;
        }
    }
    return kNoWidget;
}

Widget* Area::HitWidget(float x, float y, const UiState& state) const
{
    if (m_bounds.IsEmpty() || !m_bounds.Contains(x, y))
    {
        return nullptr;
    }
    if (!m_children.empty())
    {
        // 与 HitTest 同一套层序：后绘制的子节点在上层，先问它们。
        for (auto child = m_children.rbegin(); child != m_children.rend(); ++child)
        {
            if (Widget* hit = (*child)->HitWidget(x, y, state))
            {
                return hit;
            }
        }
        // 容器自己的命中项排在子节点之后，与 HitTest 的顺序一致。
        for (auto item = m_hitItems.rbegin(); item != m_hitItems.rend(); ++item)
        {
            if (item->widget != nullptr && HitTestItem(*item, x, y, state))
            {
                return item->widget;
            }
        }
        return nullptr;
    }
    // 面板叶子：先由面板按自己的命中规则（固定标题栏、滚动偏移、形状）定出 id，
    // 再取该命中项登记的控件；没有控件认领时返回空，由面板自己兜底收下这次按下。
    // 判定只写一份，命中 id 与指针去向因此不会各说各话。
    if (m_panel != nullptr)
    {
        const WidgetId hit = m_panel->HitContent(x, y, state, m_frame, m_hitItems);
        for (const PanelHit& item : m_hitItems)
        {
            if (item.id == hit && item.widget != nullptr)
            {
                return item.widget;
            }
        }
        return nullptr;
    }
    for (auto item = m_hitItems.rbegin(); item != m_hitItems.rend(); ++item)
    {
        if (item->widget != nullptr && HitTestItem(*item, x, y, state))
        {
            return item->widget;
        }
    }
    return nullptr;
}

void Area::CollectWidgets(std::vector<WidgetId>& out) const
{
    for (const std::unique_ptr<Area>& child : m_children)
    {
        child->CollectWidgets(out);
    }
    // 焦点顺序由面板决定：列表类内容要把行排在标题栏按钮之前，与视觉顺序一致。
    // 工具栏例外：面板内容只是右端的一小块，按钮仍排在它前面。
    if (m_panel != nullptr && m_style != AreaStyle::Toolbar)
    {
        m_panel->CollectFocus(out, m_hitItems);
        return;
    }
    for (const PanelHit& item : m_hitItems)
    {
        if (item.id != kNoWidget && FindToolbarItem(item.id) != nullptr)
        {
            out.push_back(item.id);
        }
    }
    for (const PanelHit& item : m_hitItems)
    {
        if (item.id != kNoWidget && FindToolbarItem(item.id) == nullptr)
        {
            out.push_back(item.id);
        }
    }
}

const Area* Area::FindKey(AreaKey key) const
{
    // 分割节点也可以带身份（例如侧栏容器），因此不要求是叶子。
    if (m_key == key)
    {
        return this;
    }
    for (const std::unique_ptr<Area>& child : m_children)
    {
        if (const Area* found = child->FindKey(key))
        {
            return found;
        }
    }
    return nullptr;
}

bool Area::FindWidget(WidgetId id, gfx::Rect* outBounds) const
{
    if (m_panel != nullptr)
    {
        // 滚动条不进命中表，由轨道单独认领。
        if (id == m_frame.scrollId && !m_frame.track.IsEmpty())
        {
            if (outBounds != nullptr)
            {
                *outBounds = m_frame.track;
            }
            return true;
        }
        if (m_panel->FindItem(id, outBounds, m_hitItems))
        {
            return true;
        }
    }

    for (const std::unique_ptr<Area>& child : m_children)
    {
        if (child->FindWidget(id, outBounds))
        {
            return true;
        }
    }
    for (const PanelHit& item : m_hitItems)
    {
        if (item.id == id)
        {
            if (outBounds != nullptr)
            {
                *outBounds = item.bounds;
            }
            return true;
        }
    }
    return false;
}

bool Area::RevealWidget(WidgetId id)
{
    if (m_panel != nullptr && m_panel->RevealFocus(id, m_hitItems))
    {
        return true;
    }
    for (const std::unique_ptr<Area>& child : m_children)
    {
        if (child->RevealWidget(id))
        {
            return true;
        }
    }
    for (const PanelHit& item : m_hitItems)
    {
        if (item.id == id)
        {
            return true;
        }
    }
    return false;
}

void Area::SetToolbarItems(std::vector<ToolbarItem> items)
{
    m_toolbar = std::move(items);
}

void Area::SetMenuTitles(std::vector<std::wstring> titles)
{
    m_menuTitles = std::move(titles);
}

const ToolbarItem* Area::FindToolbarItem(WidgetId id) const
{
    for (const ToolbarItem& item : m_toolbar)
    {
        if (item.id == id)
        {
            return &item;
        }
    }
    return nullptr;
}

void Area::Draw(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const Theme& theme,
                const UiState& state) const
{
    if (m_bounds.IsEmpty())
    {
        return;
    }

    if (!m_children.empty())
    {
        for (const std::unique_ptr<Area>& child : m_children)
        {
            child->Draw(renderer, text, theme, state);
        }
        return;
    }

    DrawLeaf(renderer, text, theme, state);
}

void Area::DrawLeaf(gfx::UiRenderer& renderer, gfx::TextRenderer& text, const Theme& theme,
                    const UiState& state) const
{
    const float scale = m_scale > 0.0f ? m_scale : 1.0f;
    const float padding = theme.padding * scale;
    const float hairline = std::max(scale, 1.0f);
    const float radius = theme.cornerRadius * scale;

    switch (m_style)
    {
    case AreaStyle::Root:
    {
        renderer.FillRect(m_bounds, theme.windowBackground);
        break;
    }
    case AreaStyle::Container:
    {
        // 分割容器本身不绘制，内容由子区域负责。
        break;
    }
    case AreaStyle::Header:
    {
        const layout::HeaderBands bands = layout::HeaderBandsFor(m_bounds, scale, padding);
        renderer.FillRect(m_bounds, theme.headerBackground);
        renderer.FillRect(
            { m_bounds.left, m_bounds.bottom - hairline, m_bounds.right, m_bounds.bottom },
            theme.border);
        // 两行之间的细分隔线，让文档名与菜单在视觉上也分属不同区域。
        renderer.FillRect(
            { bands.titleRow.left, bands.titleRow.bottom - hairline, bands.titleRow.right,
              bands.titleRow.bottom },
            theme.border);
        // 标题只在第一行自己的矩形里绘制：放不下时收成省略号，不会压到窗口按钮或菜单。
        renderer.PushClip(bands.titleText);
        text.DrawTextClipped(renderer, bands.titleText, 0.0f, m_title, theme.titleStyle);
        renderer.PopClip();

        const auto drawWindowButton = [&](const gfx::Rect& box, WidgetId id) {
            const bool hot = state.IsHovered(id);
            const bool down = state.IsPressed(id);

            gfx::Color fill{};
            if (id == kWindowClose)
            {
                if (hot || down)
                {
                    fill = { 0.776f, 0.157f, 0.157f, down ? 0.85f : 1.0f };
                }
            }
            else if (hot || down)
            {
                fill = down ? theme.controlPressed : theme.controlHover;
            }
            if (fill.a > 0.0f)
            {
                renderer.FillRect(box, fill);
            }

            if (state.IsFocused(id) && theme.showFocusRing)
            {
                const float inset = 4.0f * scale;
                renderer.StrokeRoundedRect(
                    { box.left + inset, box.top + inset, box.right - inset, box.bottom - inset },
                    3.0f * scale, std::max(1.0f, scale), theme.focusRing);
            }

            gfx::Color glyph = hot || down ? theme.textPrimary : theme.textSecondary;
            if (id == kWindowClose && (hot || down))
            {
                glyph = { 1.0f, 1.0f, 1.0f, 1.0f };
            }

            const float centerX = (box.left + box.right) * 0.5f;
            const float centerY = (box.top + box.bottom) * 0.5f;
            const float thickness = std::max(1.0f, scale);
            if (id == kWindowMinimize)
            {
                const float half = 5.0f * scale;
                renderer.FillRect({ centerX - half, centerY - thickness * 0.5f,
                                    centerX + half, centerY + thickness * 0.5f },
                                  glyph);
            }
            else if (id == kWindowMaximize)
            {
                const float half = 4.5f * scale;
                const float radius = 1.5f * scale;
                if (state.WindowMaximized())
                {
                    const float offset = 2.0f * scale;
                    renderer.StrokeRoundedRect({ centerX - half + offset, centerY - half - offset,
                                                 centerX + half + offset, centerY + half - offset },
                                               radius, thickness, glyph);
                    renderer.FillRect({ centerX - half - thickness, centerY - half - thickness,
                                        centerX + half + thickness, centerY + half + thickness },
                                      fill.a > 0.0f ? fill : theme.headerBackground);
                }
                renderer.StrokeRoundedRect({ centerX - half, centerY - half, centerX + half,
                                             centerY + half },
                                           radius, thickness, glyph);
            }
            else
            {
                gfx::TextStyle closeStyle = theme.bodyStyle;
                closeStyle.color = glyph;
                text.DrawTextCentered(renderer, box, L"×", closeStyle);
            }
        };

        for (const PanelHit& item : m_hitItems)
        {
            if (item.id >= kWindowMinimize && item.id <= kWindowClose)
            {
                drawWindowButton(item.bounds, item.id);
                continue;
            }

            const int index = static_cast<int>(item.id - kMenuButtonBase);
            if (index < 0 || index >= static_cast<int>(m_menuTitles.size()))
            {
                continue;
            }
            const bool open = index == state.OpenMenu();
            const bool hot = state.IsHovered(item.id);
            const bool down = state.IsPressed(item.id);

            const gfx::Color background = InteractionBackground(
                state, item.id, open ? theme.accentSoft : gfx::Color{}, theme);
            if (background.a > 0.0f)
            {
                renderer.FillRoundedRect(item.bounds, radius, background);
            }
            if (state.IsFocused(item.id))
            {
                DrawFocusRing(renderer, item.bounds, radius, scale, theme);
            }

            gfx::TextStyle menuStyle = theme.bodyStyle;
            menuStyle.color = open || hot || down ? theme.textPrimary : theme.textSecondary;
            text.DrawTextCentered(renderer, item.bounds,
                                  m_menuTitles[static_cast<size_t>(index)], menuStyle);
        }
        break;
    }
    case AreaStyle::Toolbar:
    {
        renderer.FillRect(m_bounds, theme.panelBackground);
        renderer.FillRect(
            { m_bounds.left, m_bounds.bottom - hairline, m_bounds.right, m_bounds.bottom },
            theme.border);

        for (const PanelHit& item : m_hitItems)
        {
            if (item.id == kNoWidget)
            {
                const float centerX = (item.bounds.left + item.bounds.right) * 0.5f;
                renderer.FillRect({ centerX, m_bounds.top + 8.0f * scale, centerX + hairline,
                                    m_bounds.bottom - 8.0f * scale },
                                  theme.border);
                continue;
            }

            const ToolbarItem* entry = FindToolbarItem(item.id);
            if (entry == nullptr)
            {
                continue;
            }
            const bool hot = entry->enabled && state.IsHovered(item.id);
            const bool down = entry->enabled && state.IsPressed(item.id);

            gfx::Color fill{};
            if (down)
            {
                fill = theme.controlPressed;
            }
            else if (hot)
            {
                fill = theme.controlHover;
            }
            else if (entry->toggled)
            {
                fill = theme.accentSoft;
            }
            if (fill.a > 0.0f)
            {
                renderer.FillRoundedRect(item.bounds, radius, fill);
            }
            if (entry->toggled)
            {
                renderer.StrokeRoundedRect(item.bounds, radius, hairline, theme.accent);
            }
            if (state.IsFocused(item.id))
            {
                DrawFocusRing(renderer, item.bounds, radius, scale, theme);
            }

            gfx::Color iconColor = theme.textSecondary;
            if (!entry->enabled)
            {
                iconColor.a *= 0.45f;
            }
            else if (entry->toggled)
            {
                iconColor = theme.accent;
            }
            else if (hot || down)
            {
                iconColor = theme.textPrimary;
            }

            const float iconSize = 16.0f * scale;
            const gfx::Rect icon{
                item.bounds.left + (item.bounds.Width() - iconSize) * 0.5f,
                item.bounds.top + (item.bounds.Height() - iconSize) * 0.5f,
                item.bounds.left + (item.bounds.Width() + iconSize) * 0.5f,
                item.bounds.top + (item.bounds.Height() + iconSize) * 0.5f,
            };
            DrawToolbarIcon(renderer, text, icon, entry->icon, scale, iconColor);
        }
        if (m_panel != nullptr)
        {
            const PanelPaint paint{ renderer, text, theme, state, m_panelArea, m_hitItems,
                                    scale };
            m_panel->Draw(paint);
        }
        break;
    }
    case AreaStyle::ToolColumn:
    {
        renderer.FillRect(m_bounds, theme.panelBackground);
        renderer.FillRect(
            { m_bounds.right - hairline, m_bounds.top, m_bounds.right, m_bounds.bottom },
            theme.border);

        if (m_panel != nullptr)
        {
            const PanelPaint paint{ renderer, text, theme, state, m_bounds, m_hitItems, scale };
            m_panel->Draw(paint);
        }
        break;
    }
    case AreaStyle::Canvas:
    {
        // 画布区域只负责背景；文档纸张与图层由应用层按视图变换绘制。
        renderer.FillRect(m_bounds, theme.canvasBackground);
        // 视口边缘画一圈极细的描边：拖分割条时画布底色是整片深灰，
        // 没有这道边就看不出视口在收缩，容易误以为是面板压了上来。
        renderer.FillRect({ m_bounds.right - hairline, m_bounds.top, m_bounds.right, m_bounds.bottom },
                          theme.border);
        renderer.FillRect({ m_bounds.left, m_bounds.bottom - hairline, m_bounds.right, m_bounds.bottom },
                          theme.border);
        break;
    }
    case AreaStyle::Panel:
    {
        // 面板骨架：底板 + 左边线 + 标题 + 标题下的分隔线，其余交给内容。
        renderer.FillRect(m_bounds, theme.panelBackground);
        renderer.FillRect(
            { m_bounds.left, m_bounds.top, m_bounds.left + hairline, m_bounds.bottom },
            theme.border);

        if (m_panel == nullptr)
        {
            break;
        }

        const PanelFrame& frame = m_frame;
        if (!frame.header.IsEmpty())
        {
            text.DrawTextLeft(renderer, frame.header, padding, m_title, theme.titleStyle);
            renderer.FillRect({ m_bounds.left, frame.header.bottom - hairline, m_bounds.right,
                                frame.header.bottom },
                              theme.border);
        }

        const PanelPaint paint{ renderer, text, theme, state, m_bounds, m_hitItems, scale };
        m_panel->Draw(paint);
        break;
    }
    case AreaStyle::StatusBar:
    {
        renderer.FillRect(m_bounds, theme.headerBackground);
        renderer.FillRect(
            { m_bounds.left, m_bounds.top, m_bounds.right, m_bounds.top + hairline },
            theme.border);

        if (m_panel != nullptr)
        {
            const PanelPaint paint{ renderer, text, theme, state, m_bounds, m_hitItems, scale };
            m_panel->Draw(paint);
        }
        // 区域最大化时在中间提示还原方式；这句提示由框架给出，不属于面板内容。
        if (!m_title.empty())
        {
            text.DrawTextCentered(renderer, m_bounds, m_title, theme.captionStyle);
        }
        break;
    }
    }
}

} // namespace ui
