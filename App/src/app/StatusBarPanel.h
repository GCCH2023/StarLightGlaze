#pragma once

#include "ui/Panel.h"
#include "ui/Widgets.h"

#include <string>
#include <utility>

namespace app
{

// 状态栏的三段文本：左右两段与中间坐标文字全部由宿主拼好。
// 面板只按主题样式排布，不知道这些字是怎么算出来的。
struct StatusBarText
{
    std::wstring left;
    std::wstring right;
    std::wstring cursor;
};

// 处理进度：文案与进度值由宿主同步，面板不判断任务什么时候结束。
struct StatusBarProgress
{
    std::wstring label;
    float value = 0.0f;
    bool cancelRequested = false;
};

// 状态栏内容：排版、绘制与命中都在这里，框架只画底板与上边线。
// 处理期间在右侧提供取消按钮，空闲时隐藏且不参与命中与焦点。
class StatusBarPanel final : public ui::StaticPanel
{
public:
    // 取消按钮在宿主分配段内的偏移。
    static constexpr ui::WidgetId kCancelSlot = 0;
    static constexpr ui::WidgetId kSlots = 1;

    StatusBarPanel();

    // 段基址由宿主给。kNoWidget 表示尚未分配：取消按钮照画，但点不到。
    void SetIdBase(ui::WidgetId base) noexcept { m_idBase = base; }
    ui::WidgetId IdBase() const noexcept { return m_idBase; }

    // 取消按钮的点按由控件自己认领，这里只把 id 转告宿主。
    void SetClickCallback(ui::WidgetClick callback, void* context) noexcept
    {
        m_click = callback;
        m_clickContext = context;
    }

    // 宿主每帧推一次；面板不回读宿主状态。
    void SetText(StatusBarText text) { m_text = std::move(text); }
    const StatusBarText& Text() const noexcept { return m_text; }
    void SetProgress(StatusBarProgress progress) { m_progress = std::move(progress); }
    const StatusBarProgress& Progress() const noexcept { return m_progress; }
    bool HasProgress() const noexcept { return !m_progress.label.empty(); }

    // 取消按钮的两段文案；默认值只是兜底，宿主需要别的语言就在构造后覆盖。
    void SetCancelLabels(std::wstring idle, std::wstring pending)
    {
        m_cancelIdle = std::move(idle);
        m_cancelPending = std::move(pending);
    }

    ui::PanelFrame Measure(const gfx::Rect& panel, float scale,
                           const ui::Theme& theme) const override;
    void BuildHits(const gfx::Rect& panel, float scale, const ui::Theme& theme,
                   std::vector<ui::PanelHit>& out) const override;
    // 键盘激活：取消按钮自己回答是否属于自己。
    bool Activate(ui::WidgetId id) override { return m_cancel.Id() == id && m_cancel.Activate(); }
    ui::WidgetId HitContent(float x, float y, const ui::UiState& state,
                            const ui::PanelFrame& frame,
                            const std::vector<ui::PanelHit>& hits) const override;
    void CollectFocus(std::vector<ui::WidgetId>& out,
                      const std::vector<ui::PanelHit>& hits) const override;
    bool FindItem(ui::WidgetId id, gfx::Rect* out,
                  const std::vector<ui::PanelHit>& hits) const override;
    void Draw(const ui::PanelPaint& paint) const override;

private:
    bool CanCancel() const noexcept { return HasProgress() && !m_progress.cancelRequested; }
    // 取消按钮的控件 id；未分配基址时为 kNoWidget，按钮既不亮也点不到。
    ui::WidgetId CancelId() const noexcept
    {
        return m_idBase == ui::kNoWidget ? ui::kNoWidget : m_idBase + kCancelSlot;
    }
    gfx::Rect CancelBounds(const gfx::Rect& panel, float scale, float padding) const;

    ui::WidgetId m_idBase = ui::kNoWidget;
    ui::WidgetClick m_click = nullptr;
    void* m_clickContext = nullptr;
    // 取消按钮的点击控件：几何随处理状态变化，在 BuildHits 里刷新。
    mutable ui::ClickWidget m_cancel;
    StatusBarText m_text;
    StatusBarProgress m_progress;
    std::wstring m_cancelIdle = L"取消";
    std::wstring m_cancelPending = L"取消中";
};

} // namespace app
