#pragma once

#include "gfx/Types.h"
#include "ui/Panel.h"
#include "ui/Widgets.h"

#include <chrono>
#include <functional>
#include <utility>

namespace gfx
{
class IRenderer;
class UiRenderer;
}

namespace app
{

// 导航器有两种形态：停靠时是面板内容（标题栏右侧一个"浮出"按钮），浮出时是一张
// 带标题栏的卡片。缩略图依赖文档、视图与图层纹理，属于应用数据，所以这里只保留
// 一个绘制回调；浮动卡片的位置、折叠与拖动状态由本类自己保管，几何与命中不会各算一套。
class NavigatorPanel final : public ui::StaticPanel
{
public:
    using Painter = std::function<void(gfx::IRenderer& renderer, const gfx::Rect& content,
                                       float scale)>;

    // 两个控件在宿主分配段内的偏移。
    static constexpr ui::WidgetId kContentSlot = 0;
    static constexpr ui::WidgetId kFloatSlot = 1;
    static constexpr ui::WidgetId kSlots = 2;

    NavigatorPanel();

    // 段基址由宿主给。kNoWidget 表示尚未分配：缩略图照画，但点不到。
    void SetIdBase(ui::WidgetId base) noexcept { m_idBase = base; }
    ui::WidgetId IdBase() const noexcept { return m_idBase; }

    // 停靠形态的"浮出"按钮与缩略图内容都由点击/拖动控件认领，
    // 这里只把它们要的事转告宿主。
    void SetClickCallback(ui::WidgetClick callback, void* context) noexcept
    {
        m_click = callback;
        m_clickContext = context;
    }
    // 缩略图上按下与拖动：把内容坐标交给宿主去移动视图。
    using CenterView = void (*)(void* context, float x, float y);
    void SetViewCallback(CenterView callback, void* context) noexcept
    {
        m_center = callback;
        m_centerContext = context;
    }

    // 判定双击的时间窗；平台默认值由宿主给（Win32 下是 GetDoubleClickTime）。
    void SetDoubleClickMs(std::chrono::milliseconds window) noexcept
    {
        m_doubleClickWindow = window;
    }

    // 浮动卡片的尺寸，使用时乘界面缩放。
    static constexpr float kSize = 168.0f;
    static constexpr float kHeader = 22.0f;
    static constexpr float kMargin = 14.0f;
    static constexpr float kCollapsedWidth = 46.0f;
    static constexpr float kCollapsedHeight = 30.0f;

    enum class Hit
    {
        None,
        Header,
        Collapse,
        Dock,
        Content
    };

    // 一次指针交互的结果：面板只改自己的状态，要宿主配合的事都列在这里。
    struct Step
    {
        bool consumed = false;    // 命中导航器，事件到此为止
        bool capture = false;     // 宿主需要 SetCapture
        bool centerView = false;  // 宿主需要把视图中心挪到指针处
        bool dock = false;        // 宿主需要把导航器停靠进布局
        bool changed = false;     // 位置或折叠变了，宿主需要写回工作区
        bool redraw = false;      // 只需重绘
    };

    void SetPainter(Painter painter) { m_painter = std::move(painter); }

    // 停靠形态的几何：内容区（标题栏之下、四周内缩）与标题栏右侧的浮出按钮。
    static gfx::Rect ContentRect(const gfx::Rect& panel, float scale);
    static gfx::Rect FloatButton(const gfx::Rect& panel, float scale);

    // 浮出形态的几何：卡片整块留在画布内；折叠后只剩一条标题。
    gfx::Rect FloatBounds(const gfx::Rect& canvas, float scale) const;
    Hit HitAt(float x, float y, const gfx::Rect& canvas, float scale) const;

    bool Collapsed() const { return m_collapsed; }
    void SetCollapsed(bool collapsed);
    // 吸附角：0 左上、1 右上、2 左下、3 右下。只在「从未拖动过」时作为初始位置。
    int Corner() const { return m_corner; }
    void SetCorner(int corner);

    // 拖动后的自由位置：一旦设定就优先于吸附角，松手也不再吸回去。
    // 坐标是「卡片左上角落在画布的百分之几处」，用比例而不是像素记——窗口缩放、
    // 换 DPI 之后卡片仍停在画布的同一相对位置，不会跟着屏幕尺寸漂移。
    // 比例与卡片自身尺寸无关，所以折叠/展开也不会让卡片跳一下；越界由 FloatBounds 夹回画布。
    bool FreePlaced() const { return m_freeValid; }
    float FreeAnchorX() const { return m_anchorX; }
    float FreeAnchorY() const { return m_anchorY; }
    void SetFreeAnchor(float anchorX, float anchorY);

    // 指针三件事：面板自己结算拖动、吸附与折叠，宿主只执行返回的动作。
    Step PointerDown(float x, float y, const gfx::Rect& canvas, float scale);
    Step PointerMove(float x, float y, const gfx::Rect& canvas, float scale);
    Step PointerUp(const gfx::Rect& canvas, float scale);
    bool Dragging() const { return m_dragging; }
    bool Busy() const { return m_headerPressed || m_dragging; }
    void CancelPointer();

    ui::PanelFrame Measure(const gfx::Rect& panel, float scale,
                           const ui::Theme& theme) const override;
    void BuildHits(const gfx::Rect& panel, float scale, const ui::Theme& theme,
                   std::vector<ui::PanelHit>& out) const override;
    void Draw(const ui::PanelPaint& paint) const override;

    ui::WidgetId HitContent(float x, float y, const ui::UiState& state,
                            const ui::PanelFrame& frame,
                            const std::vector<ui::PanelHit>& hits) const override;
    // 键盘激活：浮出按钮自己回答是否属于自己。
    bool Activate(ui::WidgetId id) override
    {
        return m_floatButton.Id() == id && m_floatButton.Activate();
    }

private:
    // 标题栏双击折叠；三连击不算第二次双击。
    bool DoubleClicked(float x, float y, float scale);
    // 槽位 → 控件 id；未分配基址时一律 kNoWidget。
    ui::WidgetId IdAt(ui::WidgetId slot) const noexcept
    {
        return m_idBase == ui::kNoWidget ? ui::kNoWidget : m_idBase + slot;
    }
    void BeginHeaderDrag(float x, float y, const gfx::Rect& canvas, float scale);
    // 缩略图按下与拖动共用：宿主没接回调时不认领这一下。
    bool CenterViewAt(float x, float y);
    // 客户区像素 → 画布比例；画布塌成 0 宽高时给 0，免得除零。
    void StoreAnchor(float left, float top, const gfx::Rect& canvas);

    ui::WidgetId m_idBase = ui::kNoWidget;
    ui::WidgetClick m_click = nullptr;
    void* m_clickContext = nullptr;
    CenterView m_center = nullptr;
    void* m_centerContext = nullptr;
    // 停靠形态标题栏上的"浮出"按钮：几何在 BuildHits 里刷新，点击归控件自己。
    mutable ui::ClickWidget m_floatButton;
    // 缩略图内容：按下即独占，拖动期间只改视角。
    mutable ui::PressableWidget m_content;
    Painter m_painter;
    bool m_collapsed = false;
    int m_corner = 1;
    bool m_headerPressed = false;
    bool m_moving = false;
    bool m_dragging = false;
    // 自由位置是否已生效：拖动过或从工作区读回坐标后为 true，此时 m_corner 只作为兜底。
    bool m_freeValid = false;
    // 相对位置：卡片左上角在画布宽/高上的占比，0 = 贴左/上，1 = 贴右/下。
    float m_anchorX = 0.0f;
    float m_anchorY = 0.0f;
    float m_pressX = 0.0f;
    float m_pressY = 0.0f;
    float m_grabX = 0.0f;
    float m_grabY = 0.0f;
    bool m_clickRecorded = false;
    std::chrono::steady_clock::time_point m_lastClick{};
    std::chrono::milliseconds m_doubleClickWindow{ 500 };
    float m_lastClickX = 0.0f;
    float m_lastClickY = 0.0f;
};

} // namespace app
