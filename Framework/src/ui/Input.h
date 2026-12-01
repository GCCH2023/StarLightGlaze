#pragma once

namespace ui
{

enum class PointerButton
{
    None,
    Left,
    Right,
    Middle,
};

enum class PointerAction
{
    Down,
    Move,
    Up,
    Cancel,
};

// 面板内容收到的指针输入。
// 坐标是内容坐标：屏幕横坐标不动，纵向补上当前滚动偏移，
// 与 BuildHits 登记的命中矩形是同一套，控件不必自己再算一次偏移。
struct PointerInput
{
    float x = 0.0f;
    float y = 0.0f;
    bool shift = false;
    float wheelDelta = 0.0f;
    PointerButton button = PointerButton::None;
    PointerAction action = PointerAction::Move;
};

} // namespace ui
