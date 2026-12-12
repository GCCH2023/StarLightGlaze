#pragma once

#include "gfx/Types.h"
#include "ui/Panel.h"
#include "ui/SectionStack.h"
#include "ui/Widgets.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ui
{

// 属性面板的滑块行容量。属于面板自身的布局，不再由控件层假设。
inline constexpr int kPropertySliderRows = 14;

// 一行的形态。面板按它决定行高、怎么画、算不算可拖动的滑杆；
// 具体是哪个参数不在这里——那由 id 与文案表达，面板不解释它们的含义。
enum class PropertyRowKind
{
    Slider, // 标签 + 数值 + 可拖动轨道
    Combo,  // 标签 + 当前项（可展开的下拉）
    Check,  // 开关；secondId 有效时两个开关并排
    Color,  // 标签 + 色块
};

// 属性的一个行描述：宿主拼好推下来，面板只负责排版与绘制。
struct PropertyRow
{
    PropertyRowKind kind = PropertyRowKind::Slider;
    WidgetId id = kNoWidget;
    std::wstring label;
    // 滑杆的数值文本与位置、下拉的当前项、开关状态；色块行只用到 color。
    std::wstring value;
    float position = 0.0f;
    bool checked = false;
    // 下拉是否展开：需要真正弹出列表的行打开它，其余下拉是循环行。
    bool open = false;
    gfx::Color color{};
    // 与底边之间的内缩（DIP）：开关/色块行比滑杆行矮，上下空一点节奏才一致。
    float inset = 0.0f;
    // 并排的第二个开关；kNoWidget 表示单控件行。
    WidgetId secondId = kNoWidget;
    std::wstring secondLabel;
    bool secondChecked = false;
};

// 一个分节：标题条 + 若干行。折叠状态由宿主给，面板只按它决定排不排版内容。
struct PropertySection
{
    std::wstring title;
    // 标题条的控件 id：面板把命中报给宿主，是否折叠仍由宿主决定。
    WidgetId headerId = kNoWidget;
    bool expanded = true;
    // 与上一分节之间的间距（DIP）。
    float gapBefore = 6.0f;
    std::vector<PropertyRow> rows;
};

using PropertyDocument = std::vector<PropertySection>;

// 一行的几何：未滚动的绝对坐标，绘制与命中时再减去滚动偏移。
struct PropertyRowLayout
{
    WidgetId id = kNoWidget;
    PropertyRowKind kind = PropertyRowKind::Slider;
    gfx::Rect bounds{};
    size_t section = 0;
    size_t row = 0;
};

// 属性面板的行几何：布局树只管标题与底板，内容几何由这一份统一提供。
struct PropertyLayout
{
    gfx::Rect header;
    gfx::Rect viewport;
    gfx::Rect track;
    SectionStack sections;
    // 按文档顺序排列的行；折叠的分节不产生行。
    std::vector<PropertyRowLayout> rows;
    float contentHeight = 0.0f;

    // 按控件 id 找行；没有这一行（或行所在分节折叠了）返回空。
    const PropertyRowLayout* Find(WidgetId id) const;
    gfx::Rect Bounds(WidgetId id) const;
};

// 按控件 id 找行描述；这一行不在文档里时返回空。
const PropertyRow* FindPropertyRow(const PropertyDocument& document, WidgetId id);

// 按描述量几何：绘制、命中与滑杆拖动共用这一份，不再有第二套行表。
PropertyLayout MeasurePropertyLayout(const gfx::Rect& panel, float scale, const Theme& theme,
                                     const PropertyDocument& document);

// 滑杆交互的回调：面板只管几何与拖动状态，改哪个值、要不要记历史都归宿主。
// begin 在值还没变之前调用（宿主可在此备份像素），edit 在值变化时调用，
// end 收尾；cancelled 表示捕获被抢走这类非正常结束。
struct SliderCallbacks
{
    void (*begin)(void* context, WidgetId id) = nullptr;
    void (*edit)(void* context, WidgetId id, float position) = nullptr;
    void (*end)(void* context, WidgetId id, bool cancelled) = nullptr;
    void* context = nullptr;
};

// 属性面板的内容实现：只认「分节 + 行」这一份描述，不认具体参数。
// 换一组参数，都是宿主多给几行的事，面板代码不必改。
class PropertiesPanel final : public ScrollablePanel
{
public:
    // 控件在宿主分配段内的偏移。滚动条占 0 号槽位，其余 id 全在行描述里。
    static constexpr WidgetId kScrollSlot = 0;
    static constexpr WidgetId kSlots = 1;

    PropertiesPanel() = default;

    // 段基址由宿主给。kNoWidget 表示尚未分配：滚动条不响应，行照画。
    void SetIdBase(WidgetId base) noexcept
    {
        m_idBase = base;
        SetScrollWidget(base == kNoWidget ? kNoWidget : base + kScrollSlot);
    }
    WidgetId IdBase() const noexcept { return m_idBase; }

    // 宿主每次状态变化后推一份完整描述：面板不合并旧节，也不回读宿主状态。
    void SetDocument(PropertyDocument document);
    // 面板当前展示的描述。只读：推送方向仍是宿主 → 面板。
    const PropertyDocument& Document() const noexcept { return m_document; }
    // 按面板自己的描述量几何。对外公开只是为了让用例按同一份几何取行位置。
    PropertyLayout MeasureRows(const gfx::Rect& panel, float scale, const Theme& theme) const;
    // 宿主接上滑杆回调；面板不解释 id 的含义，只按几何换算成 [0,1] 交出去。
    void SetSliderCallbacks(SliderCallbacks callbacks) noexcept { m_sliderCallbacks = callbacks; }
    // 行与分节标题的点按：面板只报 id，点下去做什么由宿主决定。
    void SetClickCallback(WidgetClick callback, void* context) noexcept
    {
        m_click = callback;
        m_clickContext = context;
    }

    PanelFrame Measure(const gfx::Rect& panel, float scale, const Theme& theme) const override;
    void BuildHits(const gfx::Rect& panel, float scale, const Theme& theme,
                   std::vector<PanelHit>& out) const override;
    void Draw(const PanelPaint& paint) const override;

    // 滑杆的拖动由面板自己持有：按下哪一行就改哪一行，抬起或取消结束。
    // 按下时按 BuildHits 那一份命中表判定，不另算几何。
    bool OnPointerDown(const PointerInput& in) override;
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp(const PointerInput& in) override;
    void OnPointerCancel() override;
    // 键盘激活：滑杆以外的行与分节标题自己回答是否属于自己。
    bool Activate(WidgetId id) override;
    WidgetId DraggingSlider() const noexcept { return m_dragSlider; }

private:
    // 按指针横坐标更新被拖的那一条，返回值是否变化。
    bool ApplySliderPoint(float x);
    void FinishSlider(bool cancelled);

    PropertyDocument m_document;
    // 指针会话：命中表与缩放在 BuildHits 时存一份，按下时直接比，不再量几何。
    mutable std::vector<PanelHit> m_sliderHits;
    // 滑杆以外的命中项各自一个点击控件；m_clickIds 记住每个控件对应的 id。
    mutable std::vector<ClickWidget> m_clickWidgets;
    mutable std::vector<WidgetId> m_clickIds;
    mutable float m_scale = 1.0f;
    SliderCallbacks m_sliderCallbacks;
    WidgetClick m_click = nullptr;
    void* m_clickContext = nullptr;
    WidgetId m_dragSlider = kNoWidget;
    // 拖动起点算出的轨道矩形：整段拖动都按它换算，布局抖动不会改变手感。
    gfx::Rect m_dragTrack;
    float m_dragPosition = -1.0f;
    WidgetId m_idBase = kNoWidget;
};

} // namespace ui
