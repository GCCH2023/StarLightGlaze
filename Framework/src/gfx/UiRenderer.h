#pragma once

#include "gfx/IRenderer.h"
#include "gfx/Types.h"

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>
#include <vector>

namespace gfx
{

// D3D11 实现的即时模式 2D 渲染器：圆角矩形实例 + 纹理四边形（字形图集等）。
// 界面只依赖 IRenderer，这里额外的帧边界与自检接口留给宿主。
class UiRenderer final : public IRenderer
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

    // 自检用：当前裁剪、栈深，以及上一帧结束时是否还有未弹出的裁剪。
    const Rect& CurrentClip() const noexcept { return m_clip; }
    size_t ClipDepth() const noexcept { return m_clipStack.size(); }
    bool HadClipImbalance() const noexcept { return m_clipImbalance; }

    // ---- IRenderer ----
    void PushClip(const Rect& rect) override;
    void PopClip() override;

    void FillRect(const Rect& rect, const Color& color) override;
    void FillRoundedRect(const Rect& rect, float radius, const Color& color) override;
    void StrokeRoundedRect(const Rect& rect, float radius, float thickness,
                           const Color& color) override;
    void FillRotatedRoundRect(const Rect& rect, float angle, float radius,
                              const Color& color) override;
    void StrokeRotatedRoundRect(const Rect& rect, float angle, float radius, float thickness,
                                const Color& color) override;
    void FillGradientQuad(const Rect& rect, const Color& topLeft, const Color& topRight,
                          const Color& bottomLeft, const Color& bottomRight) override;
    void FillGradientRoundRect(const Rect& rect, float radius, const Color& topLeft,
                               const Color& topRight, const Color& bottomLeft,
                               const Color& bottomRight) override;
    void FillGradientRoundRect(const Rect& rect, const Rect& clipRect, float radius,
                               const Color& topLeft, const Color& topRight,
                               const Color& bottomLeft, const Color& bottomRight) override;
    void DrawImageQuad(const Rect& destination, const Rect& uv, const Color& color,
                       TextureHandle texture) override;
    void DrawImageQuadCorners(const Rect& destination, const QuadUv& uv, const Color& color,
                              TextureHandle texture, TextureSampling sampling) override;
    void DrawImageQuadPremultiplied(const Rect& destination, const Rect& uv, const Color& color,
                                    TextureHandle texture) override;
    void DrawImageQuadCornersPremultiplied(const Rect& destination, const QuadUv& uv,
                                           const Color& color, TextureHandle texture,
                                           TextureSampling sampling) override;
    void DrawMaskQuad(const Rect& destination, const Rect& uv, const Color& color,
                      TextureHandle texture) override;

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
