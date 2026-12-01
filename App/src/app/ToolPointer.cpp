#include "app/ToolPointer.h"

namespace app
{

bool StrokeTool::Press(ToolContext& context, float documentX, float documentY)
{
    // Alt 取色排在落笔之前：同一次按下不能既取色又画上去。
    if (context.AltDown())
    {
        context.BeginColorSampling(documentX, documentY);
        return true;
    }
    context.BeginStroke(documentX, documentY);
    return true;
}

bool EyedropperTool::Press(ToolContext& context, float documentX, float documentY)
{
    context.BeginColorSampling(documentX, documentY);
    return true;
}

bool SelectionTool::Press(ToolContext& context, float documentX, float documentY)
{
    // Shift 加选、Alt 减选；同时按下时加选优先（与宿主原逻辑一致）。
    context.BeginSelection(documentX, documentY, context.ShiftDown(), context.AltDown());
    return true;
}

} // namespace app
