#pragma once

#include "app/Tool.h"

namespace app
{

// 按下即完的工具：魔棒、油漆桶、文字。
//
// 这三个没有"拖动预览、松手结算"的过程：按下去这一下就把活干完了，
// 不占鼠标捕获、不产生会话状态，所以合用一类。种类在构造时定死，
// Press 直接转给宿主对应的一次性动作。
//
// 与形状/渐变那种会话型工具的区别：它们的 Busy() 永远是 false，
// 宿主按完这一下就当结束，不需要等 Release 也不该等 Cancel。
enum class ClickKind
{
    MagicWand,
    Bucket,
    Text,
};

class ClickTool final : public Tool
{
public:
    explicit ClickTool(ClickKind kind) noexcept : m_kind(kind) {}

    bool Press(ToolContext& context, float documentX, float documentY) override;

private:
    ClickKind m_kind;
};

} // namespace app
