#include "app/ToolClick.h"

namespace app
{

bool ClickTool::Press(ToolContext& context, float documentX, float documentY)
{
    switch (m_kind)
    {
    case ClickKind::MagicWand:
        // Shift 加选、Alt 减选：修饰键在按下时刻由宿主采样，这里只读。
        context.SelectByColorAt(documentX, documentY, context.ShiftDown(), context.AltDown());
        return true;
    case ClickKind::Bucket:
        // 填充是否真的落下由图层状态决定，这里照样认领这一下：
        // 点在锁定层上没反应是预期行为，不该再让宿主往下分派。
        context.FillRegionAt(documentX, documentY);
        return true;
    case ClickKind::Text:
        context.BeginTextEditAt(documentX, documentY);
        return true;
    }
    return false;
}

} // namespace app
