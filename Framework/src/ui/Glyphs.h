#pragma once

#include "gfx/Types.h"

namespace gfx
{
class IRenderer;
class UiRenderer;
}

namespace ui
{

// 通用图形集：每个名字只描述画出来是什么形状，不描述它在宿主里代表什么。
// 宿主自己决定"哪个功能用哪个图形"，框架不认识画笔、图层或文档。
enum class Glyph
{
    // 笔杆收细到笔尖。
    Pen,
    // 斜置方块，中间一条分隔线。
    ChiselBlock,
    // 虚线方框。
    DashedFrame,
    // 椭圆环拖出一条尾巴。
    Loop,
    // 圆头管身，末端一个尖。
    Dropper,
    // 方框，四角各一个控制点。
    HandleFrame,
    // 方框内自左向右排开明暗竖条。
    Ramp,
    // 字母 T。
    LetterT,
    // 细杆，旁边两颗十字星。
    Wand,
    // 斜置方块，右下角一滴。
    PourBlock,
    // 斜向线段，两端各一个圆点。
    Segment,
    // 空心矩形。
    Frame,
    // 椭圆环。
    Oval,
    // S 形曲线，两端锚点。
    Bezier,
    // 虚线折线，方块节点。
    NodePath,
    // 折线，圆点节点。
    VertexChain,
    // 喷罐：罐身与喷嘴，前方散开一串越来越疏的点。
    Spray,
    // 3×3 像素格：对角与中心三格实心、其余留淡，表示硬边、无抗锯齿的像素笔。
    HardSquare,
};

// 在 bounds 内居中绘制图形。形状按 20×20 的设计网格定义，随 DPI 缩放，
// 颜色由调用方按按钮状态给出（选中/悬停/常态）。
void DrawGlyph(gfx::IRenderer& renderer, const gfx::Rect& bounds, Glyph glyph, float scale,
               const gfx::Color& color);

} // namespace ui
