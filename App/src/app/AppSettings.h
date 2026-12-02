#pragma once

namespace core
{
class Settings;
}

namespace app
{

struct AppUi;
struct EditorState;

// 把跨会话保持的编辑器设置登记到 settings：登记一次，之后 Load / Save 自动生效。
//
// 新增一项设置只在这里加一行 Bind，不需要同时改「读」与「写」两处流程；
// 被绑定的成员必须活得比 settings 久（Application 的成员顺序已满足）。
// canvasFollowPanel / navigatorDocked 属于宿主而非 EditorState，同样按引用登记。
void RegisterEditorSettings(core::Settings& settings, EditorState& state, AppUi& ui,
                            bool& canvasFollowPanel, bool& navigatorDocked);

} // namespace app
