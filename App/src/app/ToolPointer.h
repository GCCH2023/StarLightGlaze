#pragma once

#include "app/Tool.h"

namespace app
{

// 画笔/橡皮：按下开始一笔；Alt+左键改为临时取色，不落笔。
// 笔画本身仍由宿主的描边状态机推进，工具只决定这一下交给哪种会话。
class StrokeTool final : public Tool
{
public:
    bool Press(ToolContext& context, float documentX, float documentY) override;
};

// 吸管：按下开始取色，按住拖动由宿主继续取色，抬起结束。
class EyedropperTool final : public Tool
{
public:
    bool Press(ToolContext& context, float documentX, float documentY) override;
};

// 选框/套索：按下开始选区拖动；拖动与抬起仍由宿主的选区会话结算。
class SelectionTool final : public Tool
{
public:
    bool Press(ToolContext& context, float documentX, float documentY) override;
};

} // namespace app
