#pragma once

#include <string>

namespace ui
{

// 位置 [0,1] 到值 [0,1] 的两段线性映射：前半段只覆盖 lowShare，
// 让小数值获得更多拖动距离。拐点固定在 0.5，两段斜率均为正，可逆。
// 滑块渲染用位置，参数计算用值，两者不再混淆。
class UnitCurve final
{
public:
    explicit UnitCurve(float lowShare = 0.25f) noexcept;
    float ToValue(float position) const noexcept;
    float ToPosition(float value) const noexcept;
    float LowShare() const noexcept { return m_lowShare; }

private:
    float m_lowShare = 0.25f;
};

// 缩放倍率的等比刻度：位置线性变化时倍率按固定比例变化，
// 使滚轮每格、滑块每格的手感在整个量程一致。
float ZoomFromUnit(float position, float minZoom, float maxZoom) noexcept;
float ZoomToUnit(float zoom, float minZoom, float maxZoom) noexcept;

// 百分比文本：倍率越小保留越多小数位，避免低倍率被四舍五入抹平。
std::wstring FormatZoom(float zoom);

// 滑块键盘步长：fine 为真（按住 Shift）时走细调步长。
float SliderStep(bool fine) noexcept;

} // namespace ui
