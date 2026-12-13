#include "app/NavigatorPanel.h"

#include "gfx/UiRenderer.h"
#include "ui/LayoutMetrics.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace app
{

// 标题栏拖出多少像素才算"要挪位置"，而不是一次点击。
namespace
{
constexpr float kDragThreshold = 4.0f;
}

NavigatorPanel::NavigatorPanel()
{
    // 点击语义归控件：这里只在抬手时把"点了浮出"转告宿主。
    m_floatButton.SetClick([this]()
    {
        if (m_click != nullptr && IdAt(kFloatSlot) != ui::kNoWidget)
        {
            m_click(m_clickContext, IdAt(kFloatSlot));
        }
    });
    // 缩略图是拖动：按下与移动都把内容坐标交给宿主去移动视图。
    m_content.SetCallbacks(
        [this](float x, float y) { return CenterViewAt(x, y); },
        [this](float x, float y) { CenterViewAt(x, y); }, nullptr);
}

bool NavigatorPanel::CenterViewAt(float x, float y)
{
    if (m_center == nullptr)
    {
        return false;
    }
    m_center(m_centerContext, x, y);
    return true;
}

gfx::Rect NavigatorPanel::FloatBounds(const gfx::Rect& canvas, float scale) const
{
    const float margin = kMargin * scale;
    const float width = (m_collapsed ? kCollapsedWidth : kSize) * scale;
    const float height = (m_collapsed ? kCollapsedHeight : kHeader + kSize) * scale;

    float left = canvas.left + margin;
    float top = canvas.top + margin;
    if (m_freeValid)
    {
        // 按比例还原：同样的占比在更大的画布上就是更大的偏移，卡片跟着一起缩/放，
        // 而不是停在原来的像素位置、相对布局越漂越远。
        left = canvas.left + canvas.Width() * m_anchorX;
        top = canvas.top + canvas.Height() * m_anchorY;
    }
    else
    {
        switch (m_corner)
        {
        case 0:
            break;
        case 2:
            top = canvas.bottom - margin - height;
            break;
        case 3:
            left = canvas.right - margin - width;
            top = canvas.bottom - margin - height;
            break;
        default:
            left = canvas.right - margin - width;
            break;
        }
    }

    // 拖到画布外沿时整块卡片仍留在视口里，免得松手后再也找不到它。
    const float maxLeft = std::max(canvas.left, canvas.right - width);
    const float maxTop = std::max(canvas.top, canvas.bottom - height);
    left = std::clamp(left, canvas.left, maxLeft);
    top = std::clamp(top, canvas.top, maxTop);
    return { left, top, left + width, top + height };
}

NavigatorPanel::Hit NavigatorPanel::HitAt(float x, float y, const gfx::Rect& canvas,
                                          float scale) const
{
    if (canvas.IsEmpty())
    {
        return Hit::None;
    }
    const gfx::Rect box = FloatBounds(canvas, scale);
    if (!box.Contains(x, y))
    {
        return Hit::None;
    }
    if (m_collapsed)
    {
        return Hit::Header;
    }

    const float size = 18.0f * scale;
    const float gap = 2.0f * scale;
    const float rightPad = 6.0f * scale;
    const float header = kHeader * scale;
    const float top = box.top + (header - size) * 0.5f;
    const gfx::Rect dock{ box.right - rightPad - size, top, box.right - rightPad, top + size };
    const gfx::Rect collapse{ dock.left - gap - size, top, dock.left - gap, top + size };
    if (collapse.Contains(x, y))
    {
        return Hit::Collapse;
    }
    if (dock.Contains(x, y))
    {
        return Hit::Dock;
    }
    return y < box.top + header ? Hit::Header : Hit::Content;
}

void NavigatorPanel::SetCollapsed(bool collapsed)
{
    m_collapsed = collapsed;
    m_headerPressed = false;
    m_moving = false;
}

void NavigatorPanel::SetCorner(int corner)
{
    m_corner = std::clamp(corner, 0, 3);
}

void NavigatorPanel::SetFreeAnchor(float anchorX, float anchorY)
{
    m_anchorX = std::clamp(anchorX, 0.0f, 1.0f);
    m_anchorY = std::clamp(anchorY, 0.0f, 1.0f);
    // 读回工作区坐标即视为已自由摆位；画布此时可能还没建好，越界留给 FloatBounds 夹。
    m_freeValid = true;
}

void NavigatorPanel::StoreAnchor(float left, float top, const gfx::Rect& canvas)
{
    m_freeValid = true;
    m_anchorX = canvas.Width() > 0.0f
                    ? std::clamp((left - canvas.left) / canvas.Width(), 0.0f, 1.0f)
                    : 0.0f;
    m_anchorY = canvas.Height() > 0.0f
                    ? std::clamp((top - canvas.top) / canvas.Height(), 0.0f, 1.0f)
                    : 0.0f;
}

bool NavigatorPanel::DoubleClicked(float x, float y, float scale)
{
    const auto now = std::chrono::steady_clock::now();
    const float tolerance = 4.0f * scale;
    const auto gap = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastClick);
    const bool doubleClick =
        m_clickRecorded && gap <= m_doubleClickWindow &&
        std::abs(x - m_lastClickX) <= tolerance && std::abs(y - m_lastClickY) <= tolerance;
    // 双击成立后清空记录，三连击不会被当成第二次双击。
    m_clickRecorded = !doubleClick;
    m_lastClick = now;
    m_lastClickX = x;
    m_lastClickY = y;
    return doubleClick;
}

void NavigatorPanel::BeginHeaderDrag(float x, float y, const gfx::Rect& canvas, float scale)
{
    m_headerPressed = true;
    m_moving = false;
    m_pressX = x;
    m_pressY = y;
    const gfx::Rect box = FloatBounds(canvas, scale);
    m_grabX = x - box.left;
    m_grabY = y - box.top;
}

NavigatorPanel::Step NavigatorPanel::PointerDown(float x, float y, const gfx::Rect& canvas,
                                                 float scale)
{
    Step step;
    const Hit hit = HitAt(x, y, canvas, scale);
    if (hit == Hit::None)
    {
        return step;
    }
    step.consumed = true;
    switch (hit)
    {
    case Hit::Content:
        m_dragging = true;
        step.capture = true;
        step.centerView = true;
        break;
    case Hit::Header:
        if (m_collapsed)
        {
            // 折叠后整块都是标题：拖动可换角，单击展开由抬起时的位移判定。
            BeginHeaderDrag(x, y, canvas, scale);
            step.capture = true;
            break;
        }
        if (DoubleClicked(x, y, scale))
        {
            SetCollapsed(true);
            step.changed = true;
            break;
        }
        BeginHeaderDrag(x, y, canvas, scale);
        step.capture = true;
        break;
    case Hit::Collapse:
        SetCollapsed(true);
        step.changed = true;
        break;
    case Hit::Dock:
        step.dock = true;
        break;
    case Hit::None:
        break;
    }
    return step;
}

NavigatorPanel::Step NavigatorPanel::PointerMove(float x, float y, const gfx::Rect& canvas,
                                                 float scale)
{
    Step step;
    if (m_headerPressed)
    {
        if (!m_moving)
        {
            const float dx = x - m_pressX;
            const float dy = y - m_pressY;
            const float threshold = kDragThreshold * scale;
            m_moving = std::abs(dx) > threshold || std::abs(dy) > threshold;
        }
        if (m_moving)
        {
            const float width = (m_collapsed ? kCollapsedWidth : kSize) * scale;
            const float height = (m_collapsed ? kCollapsedHeight : kHeader + kSize) * scale;
            const float maxLeft = std::max(canvas.left, canvas.right - width);
            const float maxTop = std::max(canvas.top, canvas.bottom - height);
            // 一旦真的拖动过就改成自由摆位：位置优先于吸附角。存的是比例，不是像素。
            StoreAnchor(std::clamp(x - m_grabX, canvas.left, maxLeft),
                        std::clamp(y - m_grabY, canvas.top, maxTop), canvas);
            step.redraw = true;
        }
        return step;
    }
    if (m_dragging)
    {
        step.centerView = true;
    }
    return step;
}

NavigatorPanel::Step NavigatorPanel::PointerUp(const gfx::Rect& canvas, float scale)
{
    Step step;
    if (m_headerPressed)
    {
        const bool moved = m_moving;
        if (moved)
        {
            // 停在松手处：比例在拖动过程中已经写好，这里按当前画布再落一次，
            // 把「中途缩放/改窗口后被夹回画布内」的结果也记进比例里。
            const gfx::Rect box = FloatBounds(canvas, scale);
            StoreAnchor(box.left, box.top, canvas);
            // 吸附角继续跟着走，作为「清掉坐标配置」时的兜底锚点。
            const bool right = box.left + box.Width() * 0.5f >= canvas.left + canvas.Width() * 0.5f;
            const bool bottom =
                box.top + box.Height() * 0.5f >= canvas.top + canvas.Height() * 0.5f;
            m_corner = (bottom ? 2 : 0) + (right ? 1 : 0);
            m_headerPressed = false;
            m_moving = false;
            step.changed = true;
            return step;
        }
        m_headerPressed = false;
        m_moving = false;
        if (m_collapsed)
        {
            // 折叠状态下单击即展开。
            m_collapsed = false;
            step.changed = true;
        }
        return step;
    }
    if (m_dragging)
    {
        m_dragging = false;
    }
    return step;
}

void NavigatorPanel::CancelPointer()
{
    m_dragging = false;
    m_headerPressed = false;
    m_moving = false;
}

gfx::Rect NavigatorPanel::ContentRect(const gfx::Rect& panel, float scale)
{
    const float header = ui::layout::kSideTitle * scale;
    const float pad = ui::layout::kSidePadding * scale;
    if (panel.Width() <= pad * 2.0f || panel.Height() <= header + pad * 2.0f)
    {
        return {};
    }
    return { panel.left + pad, panel.top + header + pad, panel.right - pad,
             panel.bottom - pad };
}

gfx::Rect NavigatorPanel::FloatButton(const gfx::Rect& panel, float scale)
{
    const float size = 24.0f * scale;
    const float pad = ui::layout::kSidePadding * scale;
    const float header = ui::layout::kSideTitle * scale;
    const float top = panel.top + (header - size) * 0.5f;
    const float right = panel.right - pad;
    return { right - size, top, right, top + size };
}

ui::PanelFrame NavigatorPanel::Measure(const gfx::Rect& panel, float scale,
                                       const ui::Theme&) const
{
    ui::PanelFrame frame;
    frame.header = { panel.left, panel.top, panel.right,
                     panel.top + ui::layout::kSideTitle * scale };
    frame.content = ContentRect(panel, scale);
    frame.contentHeight = frame.content.Height();
    return frame;
}

void NavigatorPanel::BuildHits(const gfx::Rect& panel, float scale, const ui::Theme&,
                               std::vector<ui::PanelHit>& out) const
{
    if (m_idBase == ui::kNoWidget)
    {
        return;
    }
    const gfx::Rect button = FloatButton(panel, scale);
    m_floatButton.SetId(IdAt(kFloatSlot));
    m_floatButton.SetBounds(button);
    out.push_back({ button, IdAt(kFloatSlot), &m_floatButton });
    // 缩略图内容：按下即独占，拖动期间只改视角。
    const gfx::Rect content = ContentRect(panel, scale);
    m_content.SetId(IdAt(kContentSlot));
    m_content.SetBounds(content);
    out.push_back({ content, IdAt(kContentSlot), &m_content });
}

ui::WidgetId NavigatorPanel::HitContent(float x, float y, const ui::UiState&,
                                        const ui::PanelFrame& frame,
                                        const std::vector<ui::PanelHit>& hits) const
{
    if (frame.content.Contains(x, y))
    {
        return IdAt(kContentSlot);
    }
    // 标题栏按钮在内容区之外，默认实现不会查命中表，这里补上。
    for (auto item = hits.rbegin(); item != hits.rend(); ++item)
    {
        if (item->id != ui::kNoWidget && item->bounds.Contains(x, y))
        {
            return item->id;
        }
    }
    return ui::kNoWidget;
}

void NavigatorPanel::Draw(const ui::PanelPaint& paint) const
{
    const float scale = paint.scale > 0.0f ? paint.scale : 1.0f;
    const gfx::Rect button = FloatButton(paint.panel, scale);
    const bool hot = paint.state.IsHovered(IdAt(kFloatSlot));
    const bool down = paint.state.IsPressed(IdAt(kFloatSlot));

    if (hot || down)
    {
        paint.renderer.FillRoundedRect(button, 4.0f * scale,
                                       down ? paint.theme.controlPressed
                                            : paint.theme.controlHover);
    }

    // 两个错开的方框：前面一块斜向上浮出，表示"脱离面板"。
    const float inset = 7.0f * scale;
    const float thickness = std::max(1.0f, scale);
    const gfx::Color glyph = hot || down ? paint.theme.textPrimary : paint.theme.textSecondary;
    const gfx::Rect front{ button.left + inset, button.top + inset + 2.0f * scale,
                           button.right - inset - 2.0f * scale, button.bottom - inset };
    const gfx::Rect back{ front.left + 3.0f * scale, front.top - 4.0f * scale,
                          front.right + 3.0f * scale, front.bottom - 4.0f * scale };
    paint.renderer.StrokeRoundedRect(back, 1.5f * scale, thickness, glyph);
    paint.renderer.StrokeRoundedRect(front, 1.5f * scale, thickness, glyph);

    if (m_painter)
    {
        m_painter(paint.renderer, ContentRect(paint.panel, scale), scale);
    }
}

} // namespace app
