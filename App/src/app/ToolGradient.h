#pragma once

#include "app/Tool.h"

#include <cstdint>
#include <memory>

namespace paint
{

class BitmapLayer;

} // namespace paint

namespace app
{

// 渐变工具：一次拖动就是一条渐变，预览期间每帧都从落笔前的整层备份重算。
//
// 会话状态全在这里：宿主只问 Busy() 决定要不要抓鼠标，以及转发指针。
// 抬笔与"捕获被抢走"都走 Release（像素已经在图层上了，必须结算成可撤销的一步）；
// Cancel 才是真正丢弃——把备份整层贴回去，一个像素都不留。
class GradientTool final : public Tool
{
public:
    bool Press(ToolContext& context, float documentX, float documentY) override;
    void Drag(ToolContext& context, float documentX, float documentY, bool constrain) override;
    void Release(ToolContext& context) override;
    void Cancel(ToolContext& context) override;
    bool Busy() const noexcept override { return m_active; }

    // 最近一帧实际覆盖的范围，右下开区间；没有帧时为空。
    bool HasBounds() const noexcept { return m_hasBounds; }
    int Left() const noexcept { return m_left; }
    int Top() const noexcept { return m_top; }
    int Right() const noexcept { return m_right; }
    int Bottom() const noexcept { return m_bottom; }

private:
    // 按当前覆盖范围结算一步历史；备份与范围随会话一起清掉。
    void Settle(ToolContext& context);

    bool m_active = false;
    uint32_t m_layerId = 0;
    float m_startX = 0.0f;
    float m_startY = 0.0f;
    float m_endX = 0.0f;
    float m_endY = 0.0f;
    // 上一帧实际用的颜色与形状：增量预览拿它当"旧规格"，不能拿当前状态充数。
    gfx::Color m_previewColor{};
    bool m_previewRadial = false;
    bool m_hasBounds = false;
    int m_left = 0;
    int m_top = 0;
    int m_right = 0;
    int m_bottom = 0;
    std::shared_ptr<paint::BitmapLayer> m_backup;
};

} // namespace app
