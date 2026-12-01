#pragma once

#include "app/Tool.h"

#include <vector>

namespace app
{

// 曲线工具：每次按下追加一个锚点，按住拖动弯出该锚点的切线。
// Enter / 右键 / 双击 / 点回首尾锚点收尾并沿曲线描边，Esc 放弃整条。
//
// 会话状态全在这个对象里；Application 只在切换工具与关闭时调 Cancel。
class CurveTool final : public Tool
{
public:
    bool Press(ToolContext& ctx, float documentX, float documentY) override;
    void Drag(ToolContext& ctx, float documentX, float documentY, bool constrain) override;
    void Release(ToolContext& ctx) override;
    void Cancel(ToolContext& ctx) override;
    bool Busy() const noexcept override { return m_active; }

    // 收尾：两个以上锚点就描边并记一步历史，否则整条丢弃。
    // 右键与 Enter 走这里，双击与点回首尾锚点也走这里。
    void Finish(ToolContext& ctx);

    // 叠加层与状态栏只读这两项，不参与改写。
    const std::vector<VectorShape::CurvePoint>& Points() const noexcept { return m_points; }
    bool HandleDragging() const noexcept { return m_handleDragging; }

private:
    // 拖动中的锚点切线：Shift 吸附到 45° 的整数倍。
    void BendHandle(float documentX, float documentY, bool constrain);

    bool m_active = false;
    bool m_handleDragging = false;
    uint32_t m_layerId = 0;
    std::vector<VectorShape::CurvePoint> m_points;
    // 双击收尾：上一次按下的时刻与位置（文档坐标），两次按下靠得很近就算双击。
    uint64_t m_pressTick = 0;
    float m_pressX = 0.0f;
    float m_pressY = 0.0f;
    // 收尾后吞掉紧接着的那一按，避免双击的第二下在收尾处又开一条曲线。
    uint64_t m_finishTick = 0;
    float m_finishX = 0.0f;
    float m_finishY = 0.0f;
};

} // namespace app
