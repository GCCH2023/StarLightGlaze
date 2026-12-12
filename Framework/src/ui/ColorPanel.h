#pragma once

#include "gfx/Types.h"
#include "ui/ColorModel.h"
#include "ui/Panel.h"
#include "ui/Widgets.h"

#include <array>
#include <functional>
#include <span>
#include <vector>

namespace ui
{

// 颜色面板的滑轨数量：色相、饱和度、明度、不透明度。
inline constexpr int kColorBarCount = 4;
// 三个视图开关：色轮、滑轨、色板。
inline constexpr int kColorViewCount = 3;

// 面板里有哪些视图。三个开关是并列的布尔量，参数一多就容易把顺序写错，
// 所以打包成一个结构体按名字赋值。
struct ColorViews
{
    bool wheel = true;
    bool hsv = true;
    bool palette = true;
    int paletteCount = 0;
};

// 面板要显示的数据。宿主每帧推一次，控件因此不必认识宿主的状态类型。
// 色板用 span 引用宿主的色表，省掉每帧一次拷贝。
struct ColorPanelModel
{
    gfx::Color color;
    ColorHsvState hsv;
    std::span<const gfx::Color> swatches;
};

// 圆形命中：只在半径以内算命中，内半径以内留给更上层的控件。
// 自己接指针的控件骨架：按下即独占，移动与抬起只投给按下的那一个。
// "改什么"仍由宿主回答，控件负责"这一下归谁"，因此滑轨、色轮这类
// 会拖动的控件共用同一套手势，只在命中形状上不同。
class PressableWidget : public Widget
{
public:
    // 以下回调收到的都是面板内容坐标（滚动偏移已由框架补上）。
    using Press = std::function<bool(float x, float y)>;
    using Drag = std::function<void(float x, float y)>;
    using Release = std::function<void()>;

    void SetCallbacks(Press press, Drag drag, Release release);

    bool Dragging() const noexcept { return m_dragging; }

    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput& in) override;
    void OnPointerCancel() override;

private:
    Press m_press;
    Drag m_drag;
    Release m_release;
    bool m_dragging = false;
};

// 色轮用它表达两种形状：外环（内半径以外的一条环带）与环孔（内半径为 0 的圆盘）。
// 形状跟着控件走，命中表里只存指针，不必再为每种形状加一个分支。
class CircleHitWidget : public PressableWidget
{
public:
    CircleHitWidget() = default;

    // outer 为外半径，inner 为挖空的内半径（含边界不算命中）。
    CircleHitWidget& SetRadii(float outer, float inner = 0.0f) noexcept;

    // 纯几何判定：几何之外不看别的状态，命中协议与"这里有没有东西"共用一份。
    bool Contains(float x, float y) const noexcept;
    bool HitTest(float x, float y, const UiState& state) const noexcept override
    {
        return Enabled() && Contains(x, y);
    }

private:
    float m_outer = 0.0f;
    float m_inner = 0.0f;
};

// 一条颜色滑轨：整行都算命中，矩形走默认实现，形状上不需要再写东西。
class ColorBarHit final : public PressableWidget
{
public:
    ColorBarHit() = default;
};

// 一次点击：视图开关与色板格子只有"点一下"，没有拖动语义。
// 按下即认领并记下位置，抬手时若指针几乎没动才算点击——与框架过去
// "按下与抬起落在同一处才激活"的判定一致，拖出去松手不触发。
class ClickWidget final : public Widget
{
public:
    using Click = std::function<void()>;

    void SetClick(Click click) { m_click = std::move(click); }

    bool OnPointerDown(const PointerInput& in) override;
    void OnPointerUp(const PointerInput& in) override;
    void OnPointerCancel() override;

private:
    Click m_click;
    float m_downX = 0.0f;
    float m_downY = 0.0f;
    bool m_armed = false;
};

// 颜色面板的几何：视图开关固定在标题栏，中间的视图区可滚动。
// 视图区各行的坐标是未滚动的绝对坐标，绘制与命中时再减去滚动偏移。
struct ColorPanelLayout
{
    gfx::Rect header;
    // 视图开关（固定）：排在标题栏右侧，每个按钮控制一个视图是否出现。
    std::array<gfx::Rect, kColorViewCount> viewButtons{};
    // 可滚动视图区与滚动条轨道；为空表示面板过矮，不绘制也不命中内容。
    gfx::Rect viewport;
    gfx::Rect track;
    // 色轮视图：外环的包围盒与内嵌的饱和度/明度方框。
    // wheel 是整块占位（含上下留白），wheelRect 是外环本身的包围盒。
    gfx::Rect wheel;
    gfx::Rect wheelRect;
    gfx::Rect wheelSquare;
    float wheelRadius = 0.0f;
    float wheelThickness = 0.0f;
    // 环的内缘半径：命中判定用它划分"环孔归方框"与"环带归外环"。
    float wheelInner = 0.0f;
    // HSV 视图的四条滑轨（整行，含标签与数值；轨道是行内缩进后的那一段）。
    std::array<gfx::Rect, kColorBarCount> barRows{};
    std::array<gfx::Rect, kColorBarCount> barTracks{};
    // 色板视图：各色块与末尾的“加入当前色”格子。
    std::vector<gfx::Rect> paletteCells;
    gfx::Rect paletteAdd;
    float contentHeight = 0.0f;
};

ColorPanelLayout MeasureColorPanel(const gfx::Rect& panel, float scale, const Theme& theme,
                                   const ColorViews& views);

// HSV 与 RGBA 的换算：面板画滑轨、宿主解算拖拽位置、取色器回写都要用同一套，
// 各写一份迟早会在边界（纯黑、纯白、alpha=0）上对不齐。
gfx::Color HsvColor(float hue, float saturation, float value, float alpha);

// 色轮上的角度 ↔ 色相：0 在正右，逆时针加。画环、画指示点与实际取色共用这一份，
// 三处各写一遍迟早会在"从哪一格算红"上对不齐。
// layout 与 x/y 都是未滚动的绝对坐标；点不在环上时返回最近的角对应的色相。
float ColorWheelHue(const ColorPanelLayout& layout, float x, float y);

// 面板用到的三段控件 id。面板只按槽位取，段基址与槽位怎么拼由宿主决定。
struct ColorPanelIds
{
    // 视图开关、滚动条、四条滑轨、色轮的两块（环与方框）都在这一段里。
    WidgetId base = kNoWidget;
    // 色板格子是另一个段：数量随容量走，与上面那段不一定相邻。
    WidgetId paletteBase = kNoWidget;
    // 末尾“加入当前色”那一格。单独给，因为它是动作而不是格子。
    WidgetId paletteAdd = kNoWidget;
};

// 颜色面板的内容实现：视图开关、四条颜色滑轨与色板网格。
// 面板框架只保留底板与标题，这里负责其余全部几何、命中与绘制。
//
// 色轮的拖动由本类自己持有：按下判定分区、移动换算 HSV、抬起结束。
// 四条滑轨同理：按下认出是哪一条，之后只改那一条对应的分量。
// 宿主只负责把指针事件送到位，再把结果写回自己的状态。
class ColorPanel final : public ScrollablePanel
{
public:
    // 段内槽位。视图开关的排列顺序与视觉顺序一致；滑轨占连续 kColorBarCount 格。
    static constexpr WidgetId kViewWheelSlot = 0;
    static constexpr WidgetId kViewHsvSlot = 1;
    static constexpr WidgetId kViewPaletteSlot = 2;
    static constexpr WidgetId kScrollSlot = 3;
    static constexpr WidgetId kBarSlot = 4;
    static constexpr WidgetId kWheelRingSlot = kBarSlot + kColorBarCount;
    static constexpr WidgetId kWheelSquareSlot = kWheelRingSlot + 1;
    static constexpr WidgetId kSlots = kWheelSquareSlot + 1;

    // 用户在色轮或滑轨上改了颜色。四个分量都是最终值（alpha 来自面板模型）。
    using ColorEdit = void (*)(void* context, float hue, float saturation, float value,
                               float alpha);

    // 面板内的点击：视图开关与色板格子共用一条出口，面板只转告是哪一个，
    // 点下去该做什么由宿主决定。
    using Click = void (*)(void* context, WidgetId id);

    ColorPanel();

    // 段基址与色板 id 由宿主给。未分配（kNoWidget）时照画，但一律不登记命中。
    void SetIds(const ColorPanelIds& ids) noexcept;
    const ColorPanelIds& Ids() const noexcept { return m_ids; }

    void SetViews(const ColorViews& views) noexcept;
    void SetModel(const ColorPanelModel& model) noexcept;
    void SetEditCallback(ColorEdit callback, void* context) noexcept;
    void SetClickCallback(Click callback, void* context) noexcept;

    PanelFrame Measure(const gfx::Rect& panel, float scale, const Theme& theme) const override;
    void BuildHits(const gfx::Rect& panel, float scale, const Theme& theme,
                   std::vector<PanelHit>& out) const override;
    void Draw(const PanelPaint& paint) const override;
    WidgetId HitContent(float x, float y, const UiState& state, const PanelFrame& frame,
                        const std::vector<PanelHit>& hits) const override;

    // 指针是否落在色轮的饱和度/明度方框上（会考虑滚动偏移）。
    // 宿主用它在悬停时切换成取色光标，与"这里点下去就是取色"的语义对齐。
    bool IsOverWheelSquare(float x, float y) const;

    // 色轮拖动：按下按分区认领，之后只改自己负责的那一组分量。
    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput& in) override;
    void OnPointerCancel() override;

private:
    // 色轮块内的分区：环带改色相，环孔（含方框外那一圈）改饱和度与明度。
    // 块外返回 None，交给其余命中项。x/y 是内容坐标（已补滚动偏移）。
    enum class WheelPart
    {
        None,
        Ring,
        Square
    };
    // 槽位 → 控件 id；未分配基址时一律 kNoWidget。
    WidgetId IdAt(WidgetId slot) const noexcept
    {
        return m_ids.base == kNoWidget ? kNoWidget : m_ids.base + slot;
    }
    // 第 index 个色板格子的控件 id；段未分配时为 kNoWidget。
    WidgetId PaletteAt(size_t index) const noexcept;
    // 标题栏上的三个视图按钮不随内容滚动：命中判定要与滚动内容分开处理。
    bool IsFixedItem(WidgetId id) const noexcept;

    WheelPart HitWheelPart(float x, float y) const;
    // 按下由色轮控件接手：记录起点快照并立即生效一次。
    bool BeginWheelDrag(WheelPart part, float x, float y);
    // 按内容坐标改值并转告宿主；返回画面是否需要重绘。
    bool ApplyWheelAt(float x, float y);
    // 按下由滑轨控件接手：记下是哪一条，其余分量保持按下瞬间的值。
    bool BeginBarDrag(int index, float x, float y);
    // 按内容坐标改被拖的那一条。
    bool ApplyBarAt(float x, float y);

    ColorPanelIds m_ids;
    ColorViews m_views;
    ColorPanelModel m_model;
    ColorEdit m_edit = nullptr;
    void* m_editContext = nullptr;
    Click m_click = nullptr;
    void* m_clickContext = nullptr;
    WheelPart m_wheelDrag = WheelPart::None;
    // 正在拖的滑轨下标；与色轮互斥，两者不会同时为活动状态。
    int m_barDrag = -1;
    // 拖动起点的 HSV：拖动期间只改自己负责的分量，其余分量以这里为准。
    // 不读 m_model 是因为宿主下一帧才把新值推回来，同一帧内连续移动会读到旧值。
    ColorHsvState m_dragHsv;
    float m_dragAlpha = 1.0f;
    // 最近一次量出来的布局。命中判定要知道环内缘半径，但 HitContent 拿不到
    // scale；BuildHits / Measure 每次布局都会刷新它，命中与拖动紧随其后。
    mutable ColorPanelLayout m_layout;
    // 色轮的两块常驻命中控件：外环是环带，环孔整块归方框。
    // 布局时只更新几何与半径；命中形状与按下后的拖动会话都归它们自己。
    mutable CircleHitWidget m_wheelRing;
    mutable CircleHitWidget m_wheelSquare;
    // 四条滑轨同理：整行命中，拖动会话留在各自的控件上。
    mutable std::array<ColorBarHit, kColorBarCount> m_bars;
    // 视图开关与色板格子的点击控件：几何每次布局刷新，点击语义留在控件自己身上。
    mutable std::array<ClickWidget, kColorViewCount> m_viewButtons;
    mutable std::array<ClickWidget, kPaletteCapacity> m_paletteCells;
};

} // namespace ui
