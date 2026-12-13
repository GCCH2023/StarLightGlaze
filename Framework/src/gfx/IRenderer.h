#pragma once

#include "gfx/Texture2D.h"
#include "gfx/Types.h"

#include <cstdint>

namespace gfx
{

// 纹理取样方式：放大查看像素时用 Nearest，缩小时用 Linear 避免闪烁。
enum class TextureSampling
{
    Linear,
    Nearest,
};

// 2D 绘制接口：界面与画布只依赖这一层，具体图形 API 在实现里。
// 坐标单位为物理像素，原点位于窗口左上角。
class IRenderer
{
public:
    virtual ~IRenderer() = default;

    // 裁剪栈：PushClip 把新矩形与当前裁剪求交，PopClip 恢复上一层。
    // 嵌套滚动、弹层覆盖与画布叠加都用这一对，调用方不再需要知道外层裁剪是什么。
    virtual void PushClip(const Rect& rect) = 0;
    virtual void PopClip() = 0;

    virtual void FillRect(const Rect& rect, const Color& color) = 0;
    virtual void FillRoundedRect(const Rect& rect, float radius, const Color& color) = 0;
    virtual void StrokeRoundedRect(const Rect& rect, float radius, float thickness,
                                   const Color& color) = 0;
    // 绕矩形中心旋转 angle 弧度；rect 是未旋转时的包围盒，用于画斜线、斜置图形。
    virtual void FillRotatedRoundRect(const Rect& rect, float angle, float radius,
                                      const Color& color) = 0;
    virtual void StrokeRotatedRoundRect(const Rect& rect, float angle, float radius,
                                        float thickness, const Color& color) = 0;
    // 四角异色的矩形：四个角分别给色，内部由光栅化做**仿射**插值。不带纹理，
    // 也不做圆角/描边。双线性（比如带乘积项的两维渐变）不能只靠一次四角给色，
    // 要拆成两层一维渐变叠出来，否则三角形内部对不齐、对角线上会露接缝。
    virtual void FillGradientQuad(const Rect& rect, const Color& topLeft, const Color& topRight,
                                  const Color& bottomLeft, const Color& bottomRight) = 0;
    // 带圆角蒙版的四角渐变：rect 决定颜色插值范围，clipRect 决定圆角裁剪轮廓。
    // 多段渐变（如色相条的六段）可把每段作为 rect、把整条滑轨作为 clipRect，
    // 这样内部接缝仍是直边，只有最外侧被裁成圆角。
    virtual void FillGradientRoundRect(const Rect& rect, float radius, const Color& topLeft,
                                       const Color& topRight, const Color& bottomLeft,
                                       const Color& bottomRight) = 0;
    virtual void FillGradientRoundRect(const Rect& rect, const Rect& clipRect, float radius,
                                       const Color& topLeft, const Color& topRight,
                                       const Color& bottomLeft, const Color& bottomRight) = 0;

    // 纹理入参一律是 TextureHandle：调用方递的是不透明句柄，
    // 句柄到后端资源的翻译留在实现内部。
    // 按 RGBA 采样并乘以染色，用于位图图层等彩色纹理。
    virtual void DrawImageQuad(const Rect& destination, const Rect& uv, const Color& color,
                               TextureHandle texture) = 0;
    // 逐角 UV，用于 90° 旋转或镜像的贴图（四角 UV 不在一个矩形里）。
    // sampling 为 Nearest 时按最近的纹素取样，放大画布可看到清晰的像素块。
    virtual void DrawImageQuadCorners(const Rect& destination, const QuadUv& uv,
                                      const Color& color, TextureHandle texture,
                                      TextureSampling sampling = TextureSampling::Linear) = 0;
    // 预乘 alpha 纹理：color 的 RGB 需与 A 相同（通常都传不透明度），
    // 这样双线性采样与 ONE / INV_SRC_ALPHA 混合都不会在边缘渗出黑色。
    virtual void DrawImageQuadPremultiplied(const Rect& destination, const Rect& uv,
                                            const Color& color, TextureHandle texture) = 0;
    virtual void DrawImageQuadCornersPremultiplied(const Rect& destination, const QuadUv& uv,
                                                   const Color& color, TextureHandle texture,
                                                   TextureSampling sampling =
                                                       TextureSampling::Linear) = 0;
    // 覆盖率纹理（单通道）：采样后乘染色，字形图集用。
    virtual void DrawMaskQuad(const Rect& destination, const Rect& uv, const Color& color,
                              TextureHandle texture) = 0;
};

} // namespace gfx
