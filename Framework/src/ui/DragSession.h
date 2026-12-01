#pragma once

namespace ui
{

// 拖拽的种类：只说明"这一拖在动什么"，业务载荷（哪个面板、哪一行、哪条分割线）
// 由调用方自己保存，状态机不掺和。
enum class DragKind
{
    None,
    // 面板之间的分割条：按下即生效，按增量移动边界。
    Splitter,
    // 面板标题行：越过阈值后才开始重排，避免点击被当成拖动。
    PanelTitle,
    // 列表行：同样要过阈值，否则单击选中会一直误判成拖拽。
    ListRow
};

// 三段式拖拽状态机：按下 → 越过阈值 → 拖动。
// 统一三种拖拽的起点、阈值、增量与结束语义；纯数据、不碰 Win32 与 DPI，
// 所以能在 smoke test 里直接跑。
class DragSession final
{
public:
    // thresholdPx <= 0 表示按下即进入拖动（分割条）。
    void Begin(DragKind kind, float x, float y, float thresholdPx);
    // 记录新位置；返回 true 表示这次调用刚好越过阈值（用于初始化载荷）。
    bool Update(float x, float y);
    void End();

    DragKind Kind() const noexcept { return m_kind; }
    bool IsActive() const noexcept { return m_kind != DragKind::None; }
    bool IsDragging() const noexcept { return m_dragging; }
    bool IsKind(DragKind kind) const noexcept { return m_kind == kind; }

    float OriginX() const noexcept { return m_originX; }
    float OriginY() const noexcept { return m_originY; }
    float CurrentX() const noexcept { return m_x; }
    float CurrentY() const noexcept { return m_y; }
    // 相对按下点的总位移（判断阈值用）。
    float Dx() const noexcept { return m_x - m_originX; }
    float Dy() const noexcept { return m_y - m_originY; }
    // 相对上一次 Update 的位移（分割条按增量移动边界用）。
    float DeltaX() const noexcept { return m_deltaX; }
    float DeltaY() const noexcept { return m_deltaY; }

private:
    DragKind m_kind = DragKind::None;
    bool m_dragging = false;
    float m_threshold = 0.0f;
    float m_originX = 0.0f;
    float m_originY = 0.0f;
    float m_x = 0.0f;
    float m_y = 0.0f;
    float m_deltaX = 0.0f;
    float m_deltaY = 0.0f;
};

} // namespace ui
