#pragma once

#include "app/Tool.h"

#include <vector>

namespace app
{

// 折线工具：每次按下追加一个直边顶点，指针移动只更新橡皮筋预览。
// Enter / 双击结束开放折线，点回首个顶点闭合成多边形，Esc 放弃整条。
class PolylineTool final : public Tool
{
public:
    bool Press(ToolContext& ctx, float documentX, float documentY) override;
    void Move(ToolContext& ctx, float documentX, float documentY) override;
    void Cancel(ToolContext& ctx) override;
    bool Busy() const noexcept override { return m_active; }

    // close 为 true 时首尾相连成多边形；顶点不够时整条丢弃。
    void Finish(ToolContext& ctx, bool close);

    // 叠加层读这两项：已确定的顶点与橡皮筋末端。
    const std::vector<VectorShape::CurvePoint>& Points() const noexcept { return m_points; }
    float CursorX() const noexcept { return m_cursorX; }
    float CursorY() const noexcept { return m_cursorY; }

private:
    bool m_active = false;
    uint32_t m_layerId = 0;
    std::vector<VectorShape::CurvePoint> m_points;
    // 橡皮筋末端：指针最近一次所在的位置。
    float m_cursorX = 0.0f;
    float m_cursorY = 0.0f;
    uint64_t m_pressTick = 0;
    float m_pressX = 0.0f;
    float m_pressY = 0.0f;
    uint64_t m_finishTick = 0;
    float m_finishX = 0.0f;
    float m_finishY = 0.0f;
};

} // namespace app
