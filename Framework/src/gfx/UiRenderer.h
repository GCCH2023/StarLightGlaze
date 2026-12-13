#pragma once

#include "gfx/Texture2D.h"
#include "gfx/Types.h"

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <vector>

namespace gfx
{

// 即时模式 2D 渲染器：圆角矩形实例 + 纹理四边形（字形图集等）。
// 坐标单位为物理像素，原点位于窗口左上角。
class UiRenderer final
{
public:
    UiRenderer() = default;
    UiRenderer(const UiRenderer&) = delete;
    UiRenderer& operator=(const UiRenderer&) = delete;

    bool Initialize(ID3D11Device* device);
    void Shutdown() noexcept;

    bool IsReady() const noexcept
    {
        return m_rectPixelShader != nullptr && m_gradientRectPixelShader != nullptr;
    }

    void BeginFrame(uint32_t width, uint32_t height);
    void EndFrame();

    // 纹理取样方式：放大查看像素时用 Nearest，缩小时用 Linear 避免闪烁。
    enum class TextureSampling
    {
        Linear,
        Nearest,
    };

    // 裁剪栈：PushClip 把新矩形与当前裁剪求交，PopClip 恢复上一层。
    // 嵌套滚动、弹层覆盖与画布叠加都用这一对，调用方不再需要知道外层裁剪是什么。
    void PushClip(const Rect& rect);
    void PopClip();

    // 自检用：当前裁剪、栈深，以及上一帧结束时是否还有未弹出的裁剪。
    const Rect& CurrentClip() const noexcept { return m_clip; }
    size_t ClipDepth() const noexcept { return m_clipStack.size(); }
    bool HadClipImbalance() const noexcept { return m_clipImbalance; }

    void FillRect(const Rect& rect, const Color& color);
    void FillRoundedRect(const Rect& rect, float radius, const Color& color);
    void StrokeRoundedRect(const Rect& rect, float radius, float thickness, const Color& color);
    // 绕矩形中心旋转 angle 弧度；rect 是未旋转时的包围盒，用于画斜线、斜置图形。
    void FillRotatedRoundRect(const Rect& rect, float angle, float radius, const Color& color);
    void StrokeRotatedRoundRect(const Rect& rect, float angle, float radius, float thickness,
                                const Color& color);
    // 四角异色的矩形：四个角分别给色，内部由光栅化做**仿射**插值。不带纹理，
    // 也不做圆角/描边。双线性（比如带乘积项的两维渐变）不能只靠一次四角给色，
    // 要拆成两层一维渐变叠出来，否则三角形内部对不齐、对角线上会露接缝。
    void FillGradientQuad(const Rect& rect, const Color& topLeft, const Color& topRight,
                          const Color& bottomLeft, const Color& bottomRight);
    // 带圆角蒙版的四角渐变：rect 决定颜色插值范围，clipRect 决定圆角裁剪轮廓。
    // 多段渐变（如色相条的六段）可把每段作为 rect、把整条滑轨作为 clipRect，
    // 这样内部接缝仍是直边，只有最外侧被裁成圆角。
    void FillGradientRoundRect(const Rect& rect, float radius, const Color& topLeft,
                               const Color& topRight, const Color& bottomLeft,
                               const Color& bottomRight);
    void FillGradientRoundRect(const Rect& rect, const Rect& clipRect, float radius,
                               const Color& topLeft, const Color& topRight,
                               const Color& bottomLeft, const Color& bottomRight);
    // 纹理入参一律是 TextureHandle：调用方递的是不透明句柄，
    // 句柄到后端视图的翻译留在这个类内部。
    void DrawTextureQuad(const Rect& destination, const Rect& uv, const Color& color,
                         ID3D11ShaderResourceView* texture);
    // 按 RGBA 采样并乘以染色，用于位图图层等彩色纹理。
    void DrawImageQuad(const Rect& destination, const Rect& uv, const Color& color,
                       TextureHandle texture);
    // 逐角 UV，用于 90° 旋转或镜像的贴图（四角 UV 不在一个矩形里）。
    // sampling 为 Nearest 时按最近的纹素取样，放大画布可看到清晰的像素块。
    void DrawImageQuadCorners(const Rect& destination, const QuadUv& uv, const Color& color,
                              TextureHandle texture,
                              TextureSampling sampling = TextureSampling::Linear);
    // 预乘 alpha 纹理：color 的 RGB 需与 A 相同（通常都传不透明度），
    // 这样双线性采样与 ONE / INV_SRC_ALPHA 混合都不会在边缘渗出黑色。
    void DrawImageQuadPremultiplied(const Rect& destination, const Rect& uv, const Color& color,
                                    TextureHandle texture);
    void DrawImageQuadCornersPremultiplied(const Rect& destination, const QuadUv& uv,
                                           const Color& color, TextureHandle texture,
                                           TextureSampling sampling = TextureSampling::Linear);

private:
    struct RectInstance
    {
        float left = 0.0f;
        float top = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;
        float radius = 0.0f;
        float border = 0.0f;
        // padding0 是绕中心旋转的角度（弧度），0 表示轴对齐；padding1 暂未使用。
        float padding0 = 0.0f;
        float padding1 = 0.0f;
        Color color;
    };

    struct GradientRectInstance
    {
        float left = 0.0f;
        float top = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;
        float clipLeft = 0.0f;
        float clipTop = 0.0f;
        float clipRight = 0.0f;
        float clipBottom = 0.0f;
        // params0 是圆角半径；其余分量占位，保证后面四角颜色按 16 字节对齐。
        float params0 = 0.0f;
        float params1 = 0.0f;
        float params2 = 0.0f;
        float params3 = 0.0f;
        Color topLeft;
        Color topRight;
        Color bottomLeft;
        Color bottomRight;
    };

    struct TextVertex
    {
        float x = 0.0f;
        float y = 0.0f;
        float u = 0.0f;
        float v = 0.0f;
        Color color;
    };

    enum class CommandKind
    {
        Rects,
        GradientRects,
        Texture
    };

    enum class TextureMode
    {
        Mask,
        Color,
        // 纹理已是预乘 alpha，混合时源颜色不再乘一次 alpha。
        ColorPremultiplied,
        // 与 Color 相同，但取样用最近纹素：放大画布时像素块不被插值糊掉。
        ColorNearest,
        ColorPremultipliedNearest,
        // 顶点色直出，不采样纹理（四角渐变用）。
        Solid
    };

    struct DrawCommand
    {
        CommandKind kind = CommandKind::Rects;
        size_t first = 0;
        size_t count = 0;
        ID3D11ShaderResourceView* texture = nullptr;
        TextureMode mode = TextureMode::Mask;
        Rect clip;
    };

    bool CompileShaders();
    bool CreateStates();
    void PushRoundRect(const Rect& rect, float angle, float radius, float border,
                       const Color& color);
    void PushGradientRect(const Rect& rect, const Rect& clipRect, float radius,
                          const Color& topLeft, const Color& topRight,
                          const Color& bottomLeft, const Color& bottomRight);
    bool EnsureRectBuffer(size_t count);
    bool EnsureGradientRectBuffer(size_t count);
    bool EnsureTextBuffer(size_t count);
    void UploadRects();
    void UploadGradientRects();
    void UploadText();
    void PushTextureQuad(const Rect& destination, const QuadUv& uv, const Color& color,
                         ID3D11ShaderResourceView* texture, TextureMode mode);

    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_rectVertexShader;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_rectPixelShader;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> m_rectInputLayout;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_gradientRectVertexShader;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_gradientRectPixelShader;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> m_gradientRectInputLayout;

    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_textVertexShader;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_textPixelShader;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_imagePixelShader;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_gradientPixelShader;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> m_textInputLayout;

    Microsoft::WRL::ComPtr<ID3D11Buffer> m_viewportBuffer;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_rectBuffer;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_gradientRectBuffer;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_textBuffer;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> m_rasterizerState;
    Microsoft::WRL::ComPtr<ID3D11BlendState> m_blendState;
    Microsoft::WRL::ComPtr<ID3D11BlendState> m_premultipliedBlendState;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> m_linearClampSampler;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> m_pointClampSampler;

    uint32_t m_rectCapacity = 0;
    uint32_t m_gradientRectCapacity = 0;
    uint32_t m_textCapacity = 0;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    Rect m_clip;
    std::vector<Rect> m_clipStack;
    // 最近一帧结束时栈里还有残留：持续到下一帧正常配对的 EndFrame 才清除。
    bool m_clipImbalance = false;

    std::vector<RectInstance> m_rects;
    std::vector<GradientRectInstance> m_gradientRects;
    std::vector<TextVertex> m_vertices;
    std::vector<DrawCommand> m_commands;
};

} // namespace gfx
