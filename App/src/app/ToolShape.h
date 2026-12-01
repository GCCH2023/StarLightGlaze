#pragma once

#include "app/Tool.h"

#include <cstdint>

namespace app
{

// 绘制类形状（直线 / 矩形 / 椭圆）：按下记起点，拖动只更新叠在屏幕上的几何，
// 抬起时按当前笔刷沿路径一次性描边并记一步历史。
//
// 三个工具各持一个实例，工具 id 在构造时定死：终点几何与历史标签都按它算，
// 不需要回头问宿主"现在是哪个工具"。会话中途换工具时预览直接作废（没写像素），
// 所以不存在"拿着矩形实例去提交直线"的情况。
class ShapeTool final : public Tool
{
public:
    explicit ShapeTool(int toolId) noexcept : m_toolId(toolId) {}

    bool Press(ToolContext& context, float documentX, float documentY) override;
    void Drag(ToolContext& context, float documentX, float documentY, bool constrain) override;
    void Release(ToolContext& context) override;
    void Cancel(ToolContext& context) override;
    bool Busy() const noexcept override { return m_active; }

    // 文档坐标版本：按下与拖动本身与视图无关，消息路径与自检共用这一对入口。
    // constrain 由 Shift 决定，只影响释放时的那一份几何。
    bool Begin(ToolContext& context, float documentX, float documentY, bool constrain);
    void Update(ToolContext& context, float documentX, float documentY, bool constrain);

    // 画布叠加层要的几何：轮廓由宿主按这五个值现算，工具不碰渲染。
    int ToolId() const noexcept { return m_toolId; }
    float StartX() const noexcept { return m_startX; }
    float StartY() const noexcept { return m_startY; }
    float CurrentX() const noexcept { return m_currentX; }
    float CurrentY() const noexcept { return m_currentY; }
    bool Constrain() const noexcept { return m_constrain; }

private:
    int m_toolId;
    bool m_active = false;
    uint32_t m_layerId = 0;
    float m_startX = 0.0f;
    float m_startY = 0.0f;
    float m_currentX = 0.0f;
    float m_currentY = 0.0f;
    bool m_constrain = false;
};

} // namespace app
