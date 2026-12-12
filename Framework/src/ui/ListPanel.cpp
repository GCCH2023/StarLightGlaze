#include "ui/ListPanel.h"

#include "gfx/UiRenderer.h"
#include "ui/LayoutMetrics.h"
#include "ui/Theme.h"

namespace ui
{
namespace
{

// 标题栏按钮的边长与间距，两者一起决定一排按钮占多宽。
constexpr float kTitleButtonSize = 24.0f;
constexpr float kTitleButtonGap = 6.0f;

} // namespace

ListPanel::ListPanel()
{
    // 历史行这类没有开关的列表会把行文字铺到行尾，开关默认开着由宿主关。
    m_list.SetRowActions(true);
}

void ListPanel::SetIdBase(WidgetId base) noexcept
{
    m_idBase = base;
    // 滚动条不进命中表，由框架按轨道认领，所以 id 直接绑在滚动模型上。
    SetScrollWidget(IdAt(kScrollSlot));
}

void ListPanel::SetTitleButtons(std::vector<ListTitleButton> buttons)
{
    m_buttons = std::move(buttons);
}

bool ListPanel::TitleButtonEnabled(WidgetId id) const
{
    for (const ListTitleButton& button : m_buttons)
    {
        if (IdAt(button.slot) == id)
        {
            return button.enabled;
        }
    }
    return false;
}

void ListPanel::SetClickCallback(WidgetClick callback, void* context) noexcept
{
    m_click = callback;
    m_clickContext = context;
}

bool ListPanel::Activate(WidgetId id)
{
    for (ClickWidget& button : m_buttonHits)
    {
        if (button.Id() == id)
        {
            return button.Activate();
        }
    }
    return false;
}

void ListPanel::SetRows(std::vector<ListRow> rows)
{
    m_list.SetRows(std::move(rows));
}

gfx::Rect ListPanel::ListArea(const gfx::Rect& panel, float scale) const
{
    return { panel.left, TitleRect(panel, scale).bottom, panel.right, panel.bottom };
}

std::vector<gfx::Rect> ListPanel::PlanTitleButtons(const gfx::Rect& panel, float scale) const
{
    const float size = kTitleButtonSize * scale;
    const float gap = kTitleButtonGap * scale;
    const float right = panel.right - m_titlePadding * scale;
    const float top = panel.top + (layout::kSideTitle * scale - size) * 0.5f;

    const size_t count = m_buttons.size();
    std::vector<gfx::Rect> out;
    out.reserve(count);
    for (size_t index = 0; index < count; ++index)
    {
        // 从右往左排：最后一个贴右内边距，前面的依次往左让。
        const float steps = static_cast<float>(count - 1 - index);
        const float left = right - size * (steps + 1.0f) - gap * steps;
        out.push_back({ left, top, left + size, top + size });
    }
    return out;
}

ListMetrics ListPanel::Metrics(const gfx::Rect& panel, float scale, const Theme& theme) const
{
    return m_list.Measure(ListArea(panel, scale), scale, theme);
}

PanelFrame ListPanel::Measure(const gfx::Rect& panel, float scale, const Theme& theme) const
{
    m_metrics = m_list.Measure(ListArea(panel, scale), scale, theme);
    return MakeFrame(TitleRect(panel, scale), m_metrics.viewport, m_metrics.track,
                     m_metrics.contentHeight);
}

void ListPanel::BuildHits(const gfx::Rect& panel, float scale, const Theme&,
                          std::vector<PanelHit>& out) const
{
    // 列表行与滚动条都不进命中表：行是动态的，滚动条按轨道认领。
    if (m_idBase == kNoWidget)
    {
        return;
    }
    const std::vector<gfx::Rect> boxes = PlanTitleButtons(panel, scale);
    // 按钮控件与按钮一对一；宿主加减按钮时补建，已建好的沿用原槽位。
    const size_t before = m_buttonHits.size();
    m_buttonHits.resize(m_buttons.size());
    for (size_t index = before; index < m_buttonHits.size(); ++index)
    {
        m_buttonHits[index].SetClick([this, index]()
        {
            if (m_click != nullptr && index < m_buttons.size())
            {
                m_click(m_clickContext, IdAt(m_buttons[index].slot));
            }
        });
    }
    for (size_t index = 0; index < boxes.size() && index < m_buttons.size(); ++index)
    {
        // 不可用的按钮保持禁用：命中与按下都不认领，点下去什么也不发生。
        ClickWidget& button = m_buttonHits[index];
        button.SetId(IdAt(m_buttons[index].slot));
        button.SetBounds(boxes[index]);
        button.SetEnabled(m_buttons[index].enabled);
        out.push_back({ boxes[index], button.Id(), &button });
    }
}

WidgetId ListPanel::HitContent(float x, float y, const UiState& state, const PanelFrame& frame,
                               const std::vector<PanelHit>& hits) const
{
    // 滚动条由区域认领，这里只处理内容与标题栏按钮。
    // 按钮可用性由宿主推送，判定不再需要交互状态。
    (void)state;
    if (frame.content.Contains(x, y))
    {
        // 视口内只可能是行；行间缝隙与空列表都返回无命中。
        return m_list.WidgetAt(m_metrics, x, y, Scroll().Offset());
    }

    // 视口外只剩标题栏按钮；离开视口的行不响应点击。
    for (auto item = hits.rbegin(); item != hits.rend(); ++item)
    {
        if (TitleButtonEnabled(item->id) && item->bounds.Contains(x, y))
        {
            return item->id;
        }
    }
    return kNoWidget;
}

void ListPanel::CollectFocus(std::vector<WidgetId>& out,
                             const std::vector<PanelHit>& hits) const
{
    // 行排在标题栏按钮之前，与视觉从上到下一致。
    for (int index = 0; index < m_list.RowCount(); ++index)
    {
        const ListRow* row = m_list.Row(index);
        if (row == nullptr)
        {
            continue;
        }
        const WidgetId id = ListView::RowWidget(row->id);
        if (id != kNoWidget)
        {
            out.push_back(id);
        }
        // 行内开关紧随所在行，Tab 先到行再到眼睛/锁；没有开关的列表这里取不到 id。
        const WidgetId toggle = ListView::RowToggleWidget(row->id);
        const WidgetId lock = ListView::RowLockWidget(row->id);
        if (toggle != kNoWidget)
        {
            out.push_back(toggle);
        }
        if (lock != kNoWidget)
        {
            out.push_back(lock);
        }
    }
    for (const PanelHit& item : hits)
    {
        if (item.id != kNoWidget)
        {
            out.push_back(item.id);
        }
    }
}

bool ListPanel::FindItem(WidgetId id, gfx::Rect* out, const std::vector<PanelHit>& hits) const
{
    // 行控件：按行 id 找回当前行，矩形是未滚动的内容坐标。
    if (ListView::IsRowWidget(id) && m_list.RowCount() > 0)
    {
        const int index = m_list.IndexOfId(ListView::RowIdOf(id));
        if (index < 0)
        {
            return false;
        }
        if (out != nullptr)
        {
            *out = m_list.RowBounds(m_metrics, index);
        }
        return true;
    }
    if (ListView::IsRowActionWidget(id) && m_list.RowCount() > 0)
    {
        const int index = m_list.IndexOfId(ListView::ActionRowId(id));
        if (index < 0)
        {
            return false;
        }
        if (out != nullptr)
        {
            *out = id < ListView::kRowLockBase ? m_list.ToggleBounds(m_metrics, index)
                                               : m_list.LockBounds(m_metrics, index);
        }
        return true;
    }
    return PanelWidget::FindItem(id, out, hits);
}

void ListPanel::Draw(const PanelPaint& paint) const
{
    const std::vector<gfx::Rect> boxes = PlanTitleButtons(paint.panel, paint.scale);
    for (size_t index = 0; index < boxes.size() && index < m_buttons.size(); ++index)
    {
        const ListTitleButton& spec = m_buttons[index];
        Button button(IdAt(spec.slot), boxes[index]);
        button.SetIcon(spec.icon).SetEnabled(spec.enabled).SetToggle(spec.active);
        button.Draw(paint.renderer, paint.text, paint.state, paint.theme, paint.scale);
    }

    // 行的外观、裁剪与空状态都由列表控件负责。
    m_metrics = m_list.Measure(ListArea(paint.panel, paint.scale), paint.scale, paint.theme);
    m_list.Draw(paint.renderer, paint.text, paint.theme, paint.state, m_metrics,
                Scroll().Offset(), paint.scale, m_emptyHint);

    DrawScrollbar(paint.renderer, paint.state, paint.theme);
}

} // namespace ui
