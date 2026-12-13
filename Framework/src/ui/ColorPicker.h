#pragma once

#include "gfx/Types.h"
#include "ui/Input.h"
#include "ui/Widget.h"

#include <optional>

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

// HSV 取色弹层：饱和度/明度方块、色相条、透明度条与预览行。
// 颜色、几何与拖动状态都归本类自己；宿主只把指针送进来、把变了的颜色取走。
class ColorPicker final : public Widget
{
public:
    // 弹层的展开基准：Widget 与锚控件右对齐、贴其下方（属性面板的色块）；
    // Cursor 把锚点当成一个点，向右下展开，贴边时翻到左上。
    enum class Anchor
    {
        Widget,
        Cursor
    };

    enum class Region
    {
        None,
        SaturationValue,
        Hue,
        Alpha
    };

    void SetColor(const gfx::Color& color);
    gfx::Color Color() const;

    // anchor 为色块控件矩形，弹层与其右对齐并在空间不足时向上翻转。
    // 传 Anchor::Cursor 时 anchor 只需给出指针点（{x, y, x, y}）。
    void Open(const gfx::Rect& anchor, float scale, const gfx::Rect& windowBounds,
              Anchor mode = Anchor::Widget);
    void Close();
    bool IsOpen() const noexcept { return m_open; }
    const gfx::Rect& Bounds() const noexcept { return m_bounds; }

    Region HitTestRegion(float x, float y) const;
    gfx::Rect RegionBounds(Region region) const;

    // ---- 指针会话：按下命中某条色条就由本类接管，抬起/取消结束 ----
    // 坐标是客户区坐标。弹层是浮层、不在滚动容器里，所以没有内容坐标与屏幕
    // 坐标之分，与 HitTestRegion 用的是同一套。
    // 返回是否认领：没落在色条上（预览行、空白、弹层外）返回 false，
    // 由调用方决定是收起弹层还是当普通点击。
    bool OnPointerDown(const PointerInput& in) override;
    // 返回颜色是否变化，宿主据此决定要不要把结果写回画笔。
    bool OnPointerMove(const PointerInput& in) override;
    void OnPointerUp();
    void OnPointerCancel() override;
    // ---- Widget 统一事件签名：无参版本是既有实现，这里只做转发。 ----
    void OnPointerUp(const PointerInput&) override { OnPointerUp(); }
    CursorKind CursorAt(float x, float y) const override;
    // 浮层光标路由用：只在展开弹层内认领，未认领返回 nullopt。
    std::optional<CursorKind> PopupCursorAt(float x, float y) const;
    void Draw(const WidgetDrawContext& context) const override;
    // 正在拖动某条色条。宿主用它判断这一串鼠标消息归不归弹层。
    bool IsDragging() const noexcept { return m_dragRegion != Region::None; }

    // 按区域归一化坐标更新 h/s/v/a，坐标会被夹取到区域内。
    bool SetFromPoint(Region region, float x, float y);
    bool SetNormalized(Region region, float tx, float ty);
    // Tab 键盘焦点在三个区域间循环，方向为正/负。
    Region NextRegion(int direction) const noexcept;
    Region FocusedRegion() const noexcept { return m_focused; }
    void FocusRegion(Region region) noexcept { m_focused = region; }
    // 以归一化步长微调当前值，返回是否发生变化。
    bool Nudge(Region region, float dx, float dy);

    void Draw(gfx::IRenderer& renderer, gfx::ITextRenderer& text, const Theme& theme) const;

private:
    bool m_open = false;
    float m_scale = 1.0f;
    float m_hue = 0.0f;
    float m_saturation = 0.0f;
    float m_value = 0.0f;
    float m_alpha = 1.0f;
    gfx::Rect m_bounds;
    gfx::Rect m_sv;
    gfx::Rect m_hueBar;
    gfx::Rect m_alphaBar;
    gfx::Rect m_preview;
    Region m_focused = Region::SaturationValue;
    // 正在拖的那一条。拖动期间只改它负责的分量，其余分量原样保留。
    Region m_dragRegion = Region::None;
};

} // namespace ui
