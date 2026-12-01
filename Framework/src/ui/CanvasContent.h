#pragma once

#include "gfx/Types.h"
#include "ui/Widget.h"

namespace ui
{

// 画布内容的绘制入参。设备、交换链与帧起止都由 UiHost 负责，
// 内容只关心自己的视口、主题与当前交互状态。
struct CanvasPaint
{
    gfx::UiRenderer& renderer;
    gfx::TextRenderer& text;
    const Theme& theme;
    const UiState& state;
    const gfx::Rect& viewport;
    float scale = 1.0f;
};

// 主视图区的内容协议。框架只负责把落在画布视口里的指针与键盘事件送过来，
// 不解释笔压、倾斜、工具、选区等业务语义；绘制顺序也由框架约定。
class CanvasContent
{
public:
    virtual ~CanvasContent() = default;

    virtual void Draw(const CanvasPaint& paint) const = 0;

    // 返回 true 表示内容认领这次按下并需要鼠标捕获。
    virtual bool OnPointerDown(const PointerInput&) { return false; }
    virtual bool OnPointerMove(const PointerInput&) { return false; }
    virtual void OnPointerUp(const PointerInput&) {}
    virtual void OnPointerCancel() {}
    virtual bool OnKey(const KeyInput&) { return false; }
    virtual CursorKind CursorAt(float, float) const { return CursorKind::Arrow; }
};

} // namespace ui
