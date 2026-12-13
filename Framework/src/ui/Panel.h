#pragma once

#include "gfx/Types.h"
#include "ui/Input.h"
#include "ui/ScrollView.h"
#include "ui/Widgets.h"
#include "ui/Widget.h"

#include <vector>

namespace gfx
{
class IRenderer;
class ITextRenderer;
class TextRenderer;
class UiRenderer;
}

namespace ui
{

struct Theme;
class Area;

// 面板标题栏的常用几何：顶边固定高度的一条。内容区由各面板自行内缩。
gfx::Rect TitleRect(const gfx::Rect& panel, float scale);

// 面板内容项：宿主登记的一个内容控件。坐标是未滚动的内容坐标，
// 滚动偏移由框架在命中测试时统一施加。
struct PanelHit
{
    gfx::Rect bounds;
    WidgetId id = kNoWidget;
    // 需要非矩形命中（圆形色块、旋钮等）或自己接指针时填控件本体：
    // 命中交给控件自己判断，指针也直接投给它，坐标与 bounds 同一空间；
    // 为空则按 bounds 矩形命中，会话仍由面板处理。
    Widget* widget = nullptr;
};

// 命中项的判定：登记了控件就由控件自己回答形状，否则退回矩形。
inline bool HitTestItem(const PanelHit& item, float x, float y, const UiState& state)
{
    if (item.id == kNoWidget)
    {
        return false;
    }
    return item.widget != nullptr ? item.widget->HitTest(x, y, state)
                                  : item.bounds.Contains(x, y);
}

// 面板分帧：内容自己决定标题栏、内容区与滚动条占哪块地方。
struct PanelFrame
{
    // 标题栏矩形；为空表示内容不要标题栏。
    gfx::Rect header;
    // 可滚动内容区（不含滚动条）。为空表示面板过矮，既不绘制也不命中内容。
    gfx::Rect content;
    // 滚动条轨道；为空表示当前不需要滚动条。
    gfx::Rect track;
    // 内容总高（含视口外的部分），供宿主的滚动模型换算比例。
    float contentHeight = 0.0f;
    // 滚动条自身的控件 id。滚动条不进命中表也不进焦点顺序，
    // 由框架按轨道单独认领；kNoWidget 表示该面板的滚动条不响应。
    WidgetId scrollId = kNoWidget;
};

// 一次内容绘制的入参：绘制器、主题、交互状态与面板矩形。
// 这里只做前向声明；实现文件要调用绘制器成员，须自行包含
// "gfx/UiRenderer.h" 与 "gfx/TextRenderer.h"。
struct PanelPaint
{
    gfx::IRenderer& renderer;
    gfx::ITextRenderer& text;
    const Theme& theme;
    const UiState& state;
    // 面板整体矩形，与 Measure 收到的相同。
    const gfx::Rect& panel;
    // 布局期登记的命中项（未滚动坐标）。按控件身份遍历的场景用它，
    // 不必在绘制里把几何再算一遍。
    const std::vector<PanelHit>& hits;
    float scale = 1.0f;
};

// 面板内容协议。布局树只负责底板、标题文字与分隔线，
// 内容几何、命中项与绘制全部由宿主提供，控件层不再认识具体业务字段。
//
// 静态命中表表达不了列表这类动态内容，因此下面三个问题留给实现作答；
// 它们都有基于命中表的默认实现，普通面板不必覆盖。
class PanelWidget : public Widget
{
public:
    ~PanelWidget() override = default;

    // 按面板整体矩形算分帧。只依赖几何与主题尺寸，不依赖交互状态。
    virtual PanelFrame Measure(const gfx::Rect& panel, float scale,
                               const Theme& theme) const = 0;

    // 登记内容命中项（未滚动坐标）。theme 与绘制阶段同源，避免两边各自猜内边距；
    // 内容文字由实现自持，框架不参与，因此"画出来的"和"点得到的"天然一致。
    // 滚动条不走这里。
    virtual void BuildHits(const gfx::Rect& panel, float scale, const Theme& theme,
                           std::vector<PanelHit>& out) const = 0;

    // 当前是否可滚动；为假时滚动条不参与命中。
    virtual bool IsScrollable(const UiState& state) const = 0;
    // 当前滚动偏移，由宿主从自己的滚动模型里取。
    virtual float ScrollOffset(const UiState& state) const = 0;

    // 绘制内容。实现自行设置并恢复裁剪范围，框架不再干预。
    virtual void Draw(const PanelPaint& paint) const = 0;

    // ---- 结构性问题：默认实现够用的不必覆盖 ----

    // ---- 输入会话：内容自己决定要不要接一次按下 ----
    // 上面的几何与绘制都是 const 的纯函数；真正会改状态的交互走这里，
    // 状态留在内容自己身上，宿主只负责把事件送到位。
    // 返回 true 表示接管这次按下，后续移动与抬起都会送到同一个内容对象，
    // 直到 OnPointerUp 或 OnPointerCancel。坐标是内容坐标（见 PointerInput）。
    virtual bool OnPointerDown(const PointerInput& in) override
    {
        (void)in;
        return false;
    }
    // 返回 true 表示"画面需要重绘"。
    virtual bool OnPointerMove(const PointerInput& in) override
    {
        (void)in;
        return false;
    }
    virtual void OnPointerUp(const PointerInput& in) override { (void)in; }
    // 捕获被系统抢走或布局重排时调用：丢掉进行中的交互，不提交任何结果。
    virtual void OnPointerCancel() override {}

    // 面板内容的键盘激活（Enter/空格）。指针点按由命中到的控件自己处理，
    // 这条只回答"没有指针时这一下算什么"：面板认出这是自己的控件就转给它。
    virtual bool Activate(WidgetId id)
    {
        (void)id;
        return false;
    }

    // 内容区命中（屏幕坐标）。默认先认领滚动条轨道，再按命中项加滚动偏移查找。
    virtual WidgetId HitContent(float x, float y, const UiState& state, const PanelFrame& frame,
                                const std::vector<PanelHit>& hits) const;

    // 键盘焦点顺序。默认为命中项顺序。
    virtual void CollectFocus(std::vector<WidgetId>& out,
                              const std::vector<PanelHit>& hits) const;

    // 按 id 反查未滚动的内容矩形。
    virtual bool FindItem(WidgetId id, gfx::Rect* out,
                          const std::vector<PanelHit>& hits) const;

    // 焦点项存在时返回 true；可滚动面板同时把它滚进视口。
    virtual bool RevealFocus(WidgetId id, const std::vector<PanelHit>& hits);
};

// 面板内容的一次指针会话：命中、内容坐标换算与取消生命周期都由框架持有。
class PanelInputSession final
{
public:
    bool Begin(const std::vector<Area*>& areas, const UiState& state, bool shift, float x,
               float y);
    bool Move(const UiState& state, bool shift, float x, float y);
    void End(const UiState& state, bool shift, float x, float y);
    void Cancel() noexcept;
    bool Active() const noexcept { return m_panel != nullptr; }

private:
    bool MakeInput(const Area& area, const UiState& state, bool shift, float x, float y,
                   PointerInput& out) const;

    Area* m_area = nullptr;
    PanelWidget* m_panel = nullptr;
    // 认领这次按下的内容控件：用它期间面板不再收到指针。
    Widget* m_widget = nullptr;
};

// 可滚动面板的公共骨架：滚动状态、滚动条 id、分帧、命中与绘制都住在这里。
// 各面板只给出自己的几何与内容；宿主不再另存面板的滚动状态。
class ScrollablePanel : public PanelWidget
{
public:
    bool IsScrollable(const UiState& state) const override;
    float ScrollOffset(const UiState& state) const override;

    // 滚动模型随面板存活，宿主只通过这组引用读写偏移与拖拽状态。
    ScrollView& Scroll() noexcept { return m_scroll; }
    const ScrollView& Scroll() const noexcept { return m_scroll; }
    // 本面板滚动条的控件 id；kNoWidget 表示滚动条不响应。
    WidgetId ScrollWidget() const noexcept { return m_scrollId; }

    // 按面板矩形重算滚动范围：视口、滑轨与内容总高都由面板自己的 Measure 给出，
    // 宿主只提供区域几何与主题（滚动条尺寸来自主题）。
    void LayoutScroll(const gfx::Rect& panel, float scale, const Theme& theme);
    bool RevealFocus(WidgetId id, const std::vector<PanelHit>& hits) override;

    // 滚动后的宿主回调。偏移改变由宿主驱动，影响却可能落在面板之外
    // （如重贴下拉/取色器的锚点）；宿主注册后由面板统一转告，不必按面板类型特判。
    using ScrollCallback = void (*)(void* context);
    void SetScrollCallback(ScrollCallback callback, void* context) noexcept
    {
        m_scrollCallback = callback;
        m_scrollContext = context;
    }
    void NotifyScrolled() noexcept
    {
        if (m_scrollCallback != nullptr)
        {
            m_scrollCallback(m_scrollContext);
        }
    }

protected:
    // 绑定本面板的滚动条控件 id。滚动条不进命中表，由框架按轨道认领。
    void SetScrollWidget(WidgetId id) noexcept { m_scrollId = id; }

    // 拼分帧；滚动条 id 由 SetScrollWidget 决定。
    PanelFrame MakeFrame(const gfx::Rect& header, const gfx::Rect& content,
                         const gfx::Rect& track, float contentHeight) const;
    // 画滚动条；悬停与按下按自己的滚动条 id 判定。
    void DrawScrollbar(gfx::IRenderer& renderer, const UiState& state,
                       const Theme& theme) const;

private:
    ScrollView m_scroll;
    WidgetId m_scrollId = kNoWidget;
    ScrollCallback m_scrollCallback = nullptr;
    void* m_scrollContext = nullptr;
};

// 不滚动的面板：滚动相关的问题在这里一次答完，没有可点内容时命中表也留空。
// 各面板只需给出自己的几何、命中与绘制。
class StaticPanel : public PanelWidget
{
public:
    bool IsScrollable(const UiState&) const override { return false; }
    float ScrollOffset(const UiState&) const override { return 0.0f; }
    void BuildHits(const gfx::Rect&, float, const Theme&,
                   std::vector<PanelHit>&) const override
    {
    }
};

} // namespace ui
