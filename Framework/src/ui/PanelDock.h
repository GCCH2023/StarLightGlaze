#pragma once

#include "gfx/Types.h"
#include "ui/Area.h"
#include "ui/DragSession.h"
#include "ui/DropIndicator.h"

#include <functional>
#include <string>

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
struct LayoutNode;

// 停靠落点：把某个面板放到目标面板的哪一侧。
// axis 为 Horizontal 表示左右并排（before = 放在左边），Vertical 表示上下堆叠。
struct DockTarget
{
    AreaKey kind = kNoAreaKey;
    SplitAxis axis = SplitAxis::None;
    bool before = false;

    // 轴必须有效：只判 kind 会放过"命中到了目标却不知道该沿哪条轴插"的半成品落点。
    bool Valid() const noexcept { return kind != kNoAreaKey && axis != SplitAxis::None; }
    bool operator==(const DockTarget& other) const noexcept
    {
        return kind == other.kind && axis == other.axis && before == other.before;
    }
    bool operator!=(const DockTarget& other) const noexcept { return !(*this == other); }
};

// 面板拖放重排：按住面板标题行 → 越过阈值开始拖 → 目标面板某一侧高亮 → 松手重排。
//
// 只负责这套交互本身：几何从 Area 读，结构从 LayoutNode 改，拖拽状态机与落点
// 指示器都在内部。宿主仍然掌握自己的东西——哪个坐标算标题行（各面板标题高度与
// 归属不同）、鼠标捕获、绘制顺序、重排之后如何重建几何。
//
// 典型接线（三个消息 + 一次重建）：
//   按下：if (auto kind = dock.TitleAt(x, y); kind != kNoAreaKey &&
//              dock.Begin(kind, x, y, 4.0f * scale)) { SetCapture(window); }
//   移动：if (dock.Active() && dock.Move(x, y)) { Invalidate(); }
//   抬起：if (dock.Active() && dock.End(&layout)) { Rebuild(); }   // 改写了结构才重建
//   重建后：dock.Attach(root.get(), &layout, scale);
class PanelDock final
{
public:
    // 拖拽标签里的面板名；不设置时退化为 LayoutToken 的 ASCII 标识。
    using NameProvider = std::function<std::wstring(AreaKey)>;

    // 几何或结构变化后都要重新挂一次：两个指针只在本次交互内借用，不持有所有权。
    void Attach(const Area* root, const LayoutNode* layout) noexcept;
    void SetNameProvider(NameProvider provider) { m_names = std::move(provider); }

    // 拖动规则由宿主给：哪些区域可以拖动/作为落点，哪一块是不能被覆盖掉的主体。
    // 框架不判断"这是不是面板"——那是应用的面板清单。
    using MovablePredicate = std::function<bool(AreaKey)>;
    void SetAreaRules(MovablePredicate isMovable, AreaKey bodyArea)
    {
        m_movable = std::move(isMovable);
        m_bodyArea = bodyArea;
    }

    // 标题行命中：按 Area 的分帧取标题带（PanelWidget::Measure 给出的 header），
    // 只认可可重排的面板。面板自己不声明 header 时不会命中——那种面板的标题带
    // 只有宿主知道在哪，应由宿主自己判定后调用 Begin。
    AreaKey TitleAt(float x, float y) const;
    void SetDoubleClick(uint32_t timeMs, int spanX, int spanY) noexcept
    {
        m_doubleClickTime = timeMs;
        m_doubleClickSpanX = static_cast<float>(spanX);
        m_doubleClickSpanY = static_cast<float>(spanY);
    }
    bool TitleDoubleClicked(AreaKey source, float x, float y, uint32_t messageTime);

    // 开始一次可能的拖拽。source 由宿主判定。返回 false 表示这个面板不在当前
    // 结构里（或几何还没准备好），拖了也改不了任何东西。这里会记下它此刻的
    // 实测尺寸：松手后按落点轴沿用，面板换了邻居也不改大小。
    bool Begin(AreaKey source, float x, float y, float thresholdPx);
    // 记录位移；越过阈值之后才重算落点。返回 true 表示落点变了（宿主应重绘）。
    bool Move(float x, float y);
    // 松手。落点有效且结构真的被改写时返回 true，宿主据此重建几何。
    // 无论成功与否，会话都在这里结束。
    bool End(LayoutNode* layout);

    void Cancel() noexcept;

    bool Active() const noexcept { return m_source != kNoAreaKey; }
    bool Dragging() const noexcept { return Active() && m_drag.IsDragging(); }
    AreaKey Source() const noexcept { return m_source; }
    const DockTarget& Target() const noexcept { return m_target; }
    // 拖动开始那一刻源面板的实测尺寸（DIP）。测试与宿主都能据此解释"为什么落下去是这么宽"。
    float SourceWidth() const noexcept { return m_sourceWidth; }
    float SourceHeight() const noexcept { return m_sourceHeight; }
    float PointerX() const noexcept { return m_drag.CurrentX(); }
    float PointerY() const noexcept { return m_drag.CurrentY(); }

    // 落点解析：目标矩形内贴着哪条边 → 沿哪条轴、放在前侧还是后侧。
    // parentAxis 为目标所在容器的轴（SiblingAxis），None 表示未知，此时退回
    // "按矩形长边方向 + 中心点前后"的判断。
    static DockTarget ResolveIn(const gfx::Rect& bounds, float x, float y,
                                SplitAxis parentAxis, float scale);
    // 按当前几何找 x,y 处的面板并解析落点；没命中、不可作为目标或指回自身时无效。
    DockTarget Resolve(float x, float y, AreaKey source) const;

    // 拖动覆盖层：源面板描边 + 目标半区高亮 + 跟随指针的标签。
    void Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme,
              float scale, const gfx::Rect& client) const;

private:
    std::wstring NameOf(AreaKey kind) const;
    // 松手时新槽位沿落点轴的尺寸（DIP），0 表示给不出、交给布局树退回默认。
    float TargetExtent() const;

    DragSession m_drag;
    NameProvider m_names;
    MovablePredicate m_movable;
    // 不能被停靠覆盖掉的主体区域；kNoAreaKey 表示不限制。
    AreaKey m_bodyArea = kNoAreaKey;
    const Area* m_root = nullptr;
    const LayoutNode* m_layout = nullptr;
    AreaKey m_source = kNoAreaKey;
    DockTarget m_target;
    // 源面板拖动前的实测尺寸（DIP）：面板的宽高是它自己的属性，不该因为换了
    // 邻居就跟着变。跨轴停靠时"原来的宽度"不是新位置上的长度，因此不做换算——
    // 取沿落点轴的那一个，只有它确实是"这一侧的尺寸"。
    float m_sourceWidth = 0.0f;
    float m_sourceHeight = 0.0f;
    AreaKey m_titleClickKind = kNoAreaKey;
    uint32_t m_titleClickTime = 0;
    gfx::Point m_titleClickPoint{};
    uint32_t m_doubleClickTime = 500;
    float m_doubleClickSpanX = 4.0f;
    float m_doubleClickSpanY = 4.0f;
};

} // namespace ui
