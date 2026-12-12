#pragma once

#include "gfx/Types.h"
#include "ui/Control.h"
#include "ui/ListView.h"
#include "ui/Panel.h"
#include "ui/Widgets.h"

#include <string>
#include <utility>
#include <vector>

namespace ui
{

// 标题栏上的一枚按钮。slot 是相对段基址的偏移（面板不解释它的值），
// 向量顺序即视觉顺序：第一个在最左，最后一个贴着右内边距。
struct ListTitleButton
{
    WidgetId slot = 1;
    ControlIcon icon = ControlIcon::None;
    bool enabled = false;
    // 保持型按钮的按下态（例如"当前层已剪贴"）：激活时图标用强调色。
    bool active = false;
};

// 标题栏带按钮的滚动列表：行的模型、几何、绘制与命中都交给 ui::ListView，
// 面板只做两件事——按槽位排布标题栏按钮，以及把"这枚按钮现在能不能点"转发出去。
// 行里有什么（图层、历史、任务）是宿主的知识，面板一概不问。
class ListPanel final : public ScrollablePanel
{
public:
    // 滚动条固定占段内 0 号槽位；标题栏按钮由宿主从 1 起自己排。
    static constexpr WidgetId kScrollSlot = 0;

    ListPanel();

    // 段基址由宿主给。kNoWidget 表示尚未分配：按钮与行照画，但都不登记命中。
    void SetIdBase(WidgetId base) noexcept;
    WidgetId IdBase() const noexcept { return m_idBase; }

    // 标题栏按钮（含可用性）。宿主每帧推一次，绘制与命中共用同一份。
    void SetTitleButtons(std::vector<ListTitleButton> buttons);
    const std::vector<ListTitleButton>& TitleButtons() const noexcept { return m_buttons; }
    // 按控件 id 查可用性；查不到返回 false（点不到比误点安全）。
    bool TitleButtonEnabled(WidgetId id) const;

    // 标题栏按钮的点按：面板只报按钮 id，动作由宿主决定。
    void SetClickCallback(WidgetClick callback, void* context) noexcept;

    // 键盘激活：标题栏按钮自己回答是否属于自己。
    bool Activate(WidgetId id) override;

    // 行尾是否带眼睛/锁这类开关。历史行没有，图层行有。
    void SetRowActions(bool enabled) { m_list.SetRowActions(enabled); }

    void SetRows(std::vector<ListRow> rows);
    ListView& List() noexcept { return m_list; }
    const ListView& List() const noexcept { return m_list; }

    // 标题栏内边距取自主题，按钮的绘制与命中必须共用同一个值。
    void SetTitlePadding(float padding) noexcept { m_titlePadding = padding; }
    // 空列表提示；由宿主注入，控件层不知道这里该写什么。
    void SetEmptyHint(std::wstring hint) { m_emptyHint = std::move(hint); }

    ListMetrics Metrics(const gfx::Rect& panel, float scale, const Theme& theme) const;

    PanelFrame Measure(const gfx::Rect& panel, float scale, const Theme& theme) const override;
    void BuildHits(const gfx::Rect& panel, float scale, const Theme& theme,
                   std::vector<PanelHit>& out) const override;
    WidgetId HitContent(float x, float y, const UiState& state, const PanelFrame& frame,
                        const std::vector<PanelHit>& hits) const override;
    void CollectFocus(std::vector<WidgetId>& out,
                      const std::vector<PanelHit>& hits) const override;
    bool FindItem(WidgetId id, gfx::Rect* out, const std::vector<PanelHit>& hits) const override;
    void Draw(const PanelPaint& paint) const override;

private:
    // 槽位 → 控件 id；未分配基址时一律 kNoWidget。
    WidgetId IdAt(WidgetId slot) const noexcept
    {
        return m_idBase == kNoWidget ? kNoWidget : m_idBase + slot;
    }
    // 标题栏之下整块交给列表；滚动条由框架按轨道单独认领。
    gfx::Rect ListArea(const gfx::Rect& panel, float scale) const;
    // 按钮几何，下标与 m_buttons 对齐；绘制与命中共用这一份。
    std::vector<gfx::Rect> PlanTitleButtons(const gfx::Rect& panel, float scale) const;

    WidgetId m_idBase = kNoWidget;
    std::vector<ListTitleButton> m_buttons;
    // 标题栏按钮的点击控件，与 m_buttons 对齐：按下归控件，产物只有 id。
    mutable std::vector<ClickWidget> m_buttonHits;
    WidgetClick m_click = nullptr;
    void* m_clickContext = nullptr;
    ListView m_list;
    mutable ListMetrics m_metrics;
    float m_titlePadding = 0.0f;
    std::wstring m_emptyHint;
};

} // namespace ui
