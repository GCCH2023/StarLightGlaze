#pragma once

#include "gfx/Types.h"

namespace gfx
{
class IRenderer;
class UiRenderer;
}

namespace ui
{

struct Theme;

// 拖拽落点指示器：既能在列表里画插入线，也能在面板停靠时高亮目标半区。
// 只保存几何与缩放，不掺和拖拽状态机；槽位、滚动与目标矩形均由调用方给出。
class DropIndicator final
{
public:
    // 列表纵向排列时用：slot 为插入槽位（0..行数），viewport 为可视区，
    // rowPitch 为行距，scroll 为已滚动距离。线会被夹在可视区内。
    void SetRowSlot(int slot, const gfx::Rect& viewport, float rowPitch, float scroll,
                    float scale);
    // 面板停靠预览：沿轴把 bounds 切成两半，高亮将要放置的那一半，
    // 并在分隔边上画一条较粗的边界条。
    void SetDockRegion(const gfx::Rect& bounds, bool horizontal, bool before, float scale);
    // 调用方已算好插入线矩形时直接用这个覆盖。
    void SetLine(const gfx::Rect& line, float scale);
    void Clear();

    bool IsVisible() const noexcept { return m_mode != Mode::None; }
    // 插入线或高亮半区的矩形；隐藏时为空。
    const gfx::Rect& Bounds() const noexcept { return m_mode == Mode::Region ? m_region : m_line; }

    void Draw(gfx::IRenderer& renderer, const Theme& theme) const;

private:
    enum class Mode
    {
        None,
        Line,
        Region
    };

    Mode m_mode = Mode::None;
    gfx::Rect m_line;
    gfx::Rect m_region;
    gfx::Rect m_edge;
    float m_scale = 1.0f;
};

} // namespace ui
