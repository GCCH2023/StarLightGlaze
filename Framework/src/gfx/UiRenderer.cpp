#include "gfx/UiRenderer.h"

#include "core/Log.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string_view>

namespace gfx
{
namespace
{
    constexpr size_t kInitialRectCapacity = 256;
    constexpr size_t kInitialTextCapacity = 1024;

    const char* const kShaderSource = R"(
cbuffer ViewportConstants : register(b0)
{
    float2 viewportSize;
    float2 viewportPadding;
};

struct RectInput
{
    float4 rect : RECT0;
    float2 params : PARAMS0;
    float2 padding : PADDING0;
    float4 color : COLOR0;
    uint vertexId : SV_VertexID;
};

struct RectOutput
{
    float4 position : SV_Position;
    float2 local : TEXCOORD0;
    float2 halfSize : TEXCOORD1;
    float2 params : TEXCOORD2;
    float4 color : COLOR0;
};

float2 CornerOffset(uint id)
{
    if (id == 0) return float2(0.0, 0.0);
    if (id == 1) return float2(1.0, 0.0);
    if (id == 2) return float2(0.0, 1.0);
    if (id == 3) return float2(1.0, 0.0);
    if (id == 4) return float2(1.0, 1.0);
    return float2(0.0, 1.0);
}

RectOutput VSRect(RectInput input)
{
    float2 corner = CornerOffset(input.vertexId);
    float2 center = (input.rect.xy + input.rect.zw) * 0.5;
    float2 halfSize = (input.rect.zw - input.rect.xy) * 0.5;
    // padding.x 为绕中心旋转的角度；旋转时四边各多铺 1px，让 SDF 在边缘外侧
    // 也能算出亚像素覆盖，未旋转时保持原来的像素对齐。
    float angle = input.padding.x;
    float pad = abs(angle) > 0.0001 ? 1.0 : 0.0;
    float2 local = (corner * 2.0 - 1.0) * (halfSize + pad);
    float2 pixel = center + float2(local.x * cos(angle) - local.y * sin(angle),
                                   local.x * sin(angle) + local.y * cos(angle));

    RectOutput output;
    output.position = float4(pixel.x / viewportSize.x * 2.0 - 1.0,
                             1.0 - pixel.y / viewportSize.y * 2.0,
                             0.0, 1.0);
    output.local = local;
    output.halfSize = halfSize;
    output.params = input.params;
    output.color = input.color;
    return output;
}

float RoundedBoxSdf(float2 localPosition, float2 halfSize, float radius)
{
    float2 q = abs(localPosition) - halfSize + radius;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

float4 PSRect(RectOutput input) : SV_Target
{
    float radius = min(input.params.x, min(input.halfSize.x, input.halfSize.y));
    float border = input.params.y;
    float distance = RoundedBoxSdf(input.local, input.halfSize, radius);
    float aa = max(fwidth(distance), 0.0001);

    float coverage;
    if (border > 0.0)
    {
        float band = max(distance, -distance - border);
        coverage = saturate(0.5 - band / aa);
    }
    else
    {
        coverage = saturate(0.5 - distance / aa);
    }
    return float4(input.color.rgb, input.color.a * coverage);
}

struct TextInput
{
    float2 position : POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

struct TextOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

TextOutput VSText(TextInput input)
{
    TextOutput output;
    output.position = float4(input.position.x / viewportSize.x * 2.0 - 1.0,
                             1.0 - input.position.y / viewportSize.y * 2.0,
                             0.0, 1.0);
    output.uv = input.uv;
    output.color = input.color;
    return output;
}

Texture2D atlasTexture : register(t0);
SamplerState atlasSampler : register(s0);

float4 PSText(TextOutput input) : SV_Target
{
    float alpha = atlasTexture.Sample(atlasSampler, input.uv).r;
    return float4(input.color.rgb, input.color.a * alpha);
}

float4 PSImage(TextOutput input) : SV_Target
{
    return atlasTexture.Sample(atlasSampler, input.uv) * input.color;
}

// 顶点色直接输出：四角异色的矩形靠光栅化插值铺满，不需要纹理。
float4 PSGradient(TextOutput input) : SV_Target
{
    return input.color;
}

// 带圆角蒙版的渐变矩形：rect 决定颜色插值范围，clipRect 决定圆角轮廓。
// 色相条分成六段时，每段用各自的 rect 取色，但共用整条滑轨的 clipRect，
// 内部接缝仍是直边，只有最外侧被裁成圆角。
struct GradientRectInput
{
    float4 rect : RECT0;
    float4 clipRect : RECT1;
    float4 params : PARAMS0;
    float4 color0 : COLOR0;
    float4 color1 : COLOR1;
    float4 color2 : COLOR2;
    float4 color3 : COLOR3;
    uint vertexId : SV_VertexID;
};

struct GradientRectOutput
{
    float4 position : SV_Position;
    float2 colorUv : TEXCOORD0;
    float2 maskLocal : TEXCOORD1;
    float2 maskHalfSize : TEXCOORD2;
    float4 params : TEXCOORD3;
    float4 color0 : COLOR0;
    float4 color1 : COLOR1;
    float4 color2 : COLOR2;
    float4 color3 : COLOR3;
};

GradientRectOutput VSGradientRect(GradientRectInput input)
{
    float2 center = (input.rect.xy + input.rect.zw) * 0.5;
    float2 halfSize = (input.rect.zw - input.rect.xy) * 0.5;
    float2 corner = CornerOffset(input.vertexId);
    float2 pixel = center + (corner * 2.0 - 1.0) * halfSize;

    GradientRectOutput output;
    output.position = float4(pixel.x / viewportSize.x * 2.0 - 1.0,
                             1.0 - pixel.y / viewportSize.y * 2.0,
                             0.0, 1.0);
    output.colorUv = corner;
    float2 clipCenter = (input.clipRect.xy + input.clipRect.zw) * 0.5;
    output.maskLocal = pixel - clipCenter;
    output.maskHalfSize = (input.clipRect.zw - input.clipRect.xy) * 0.5;
    output.params = input.params;
    output.color0 = input.color0;
    output.color1 = input.color1;
    output.color2 = input.color2;
    output.color3 = input.color3;
    return output;
}

float4 PSGradientRect(GradientRectOutput input) : SV_Target
{
    float radius = min(input.params.x, min(input.maskHalfSize.x, input.maskHalfSize.y));
    float distance = RoundedBoxSdf(input.maskLocal, input.maskHalfSize, radius);
    float coverage = saturate(0.5 - distance / max(fwidth(distance), 0.0001));
    float4 top = lerp(input.color0, input.color1, input.colorUv.x);
    float4 bottom = lerp(input.color2, input.color3, input.colorUv.x);
    float4 color = lerp(top, bottom, input.colorUv.y);
    return float4(color.rgb, color.a * coverage);
}
)";

    bool SameClip(const Rect& a, const Rect& b)
    {
        return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
    }

    Microsoft::WRL::ComPtr<ID3DBlob> CompileShader(const char* entryPoint, const char* target)    {
        UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
        flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif

        Microsoft::WRL::ComPtr<ID3DBlob> code;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const HRESULT hr = D3DCompile(
            kShaderSource, std::strlen(kShaderSource), nullptr, nullptr, nullptr,
            entryPoint, target, flags, 0, &code, &errors);
        if (FAILED(hr))
        {
            if (errors != nullptr)
            {
                std::string_view message(static_cast<const char*>(errors->GetBufferPointer()),
                                         errors->GetBufferSize());
                while (!message.empty() &&
                       (message.back() == '\0' || message.back() == '\n' || message.back() == '\r'))
                {
                    message.remove_suffix(1);
                }
                SLG_LOG_ERROR("shader '{}' failed to compile: {}", entryPoint, message);
            }
            else
            {
                SLG_LOG_ERROR("shader '{}' failed to compile (0x{:08X})",
                             entryPoint, static_cast<unsigned>(hr));
            }
            return nullptr;
        }
        return code;
    }
}

bool UiRenderer::Initialize(ID3D11Device* device)
{
    if (device == nullptr)
    {
        return false;
    }

    m_device = device;
    m_device->GetImmediateContext(&m_context);
    if (m_context == nullptr)
    {
        SLG_LOG_ERROR("UiRenderer: immediate context unavailable");
        return false;
    }

    return CompileShaders() && CreateStates();
}

void UiRenderer::Shutdown() noexcept
{
    m_rects.clear();
    m_gradientRects.clear();
    m_vertices.clear();
    m_commands.clear();
    m_rectCapacity = 0;
    m_gradientRectCapacity = 0;
    m_textCapacity = 0;
    m_width = 0;
    m_height = 0;

    m_linearClampSampler.Reset();
    m_pointClampSampler.Reset();
    m_premultipliedBlendState.Reset();
    m_blendState.Reset();
    m_rasterizerState.Reset();
    m_rectBuffer.Reset();
    m_gradientRectBuffer.Reset();
    m_textBuffer.Reset();
    m_viewportBuffer.Reset();
    m_rectInputLayout.Reset();
    m_gradientRectInputLayout.Reset();
    m_textInputLayout.Reset();
    m_gradientPixelShader.Reset();
    m_imagePixelShader.Reset();
    m_rectPixelShader.Reset();
    m_rectVertexShader.Reset();
    m_gradientRectPixelShader.Reset();
    m_gradientRectVertexShader.Reset();
    m_textPixelShader.Reset();
    m_textVertexShader.Reset();
    m_context.Reset();
    m_device.Reset();
}

bool UiRenderer::CompileShaders()
{
    const Microsoft::WRL::ComPtr<ID3DBlob> rectVs = CompileShader("VSRect", "vs_4_0");
    const Microsoft::WRL::ComPtr<ID3DBlob> rectPs = CompileShader("PSRect", "ps_4_0");
    const Microsoft::WRL::ComPtr<ID3DBlob> gradientRectVs =
        CompileShader("VSGradientRect", "vs_4_0");
    const Microsoft::WRL::ComPtr<ID3DBlob> gradientRectPs =
        CompileShader("PSGradientRect", "ps_4_0");
    const Microsoft::WRL::ComPtr<ID3DBlob> textVs = CompileShader("VSText", "vs_4_0");
    const Microsoft::WRL::ComPtr<ID3DBlob> textPs = CompileShader("PSText", "ps_4_0");
    const Microsoft::WRL::ComPtr<ID3DBlob> imagePs = CompileShader("PSImage", "ps_4_0");
    const Microsoft::WRL::ComPtr<ID3DBlob> gradientPs = CompileShader("PSGradient", "ps_4_0");
    if (rectVs == nullptr || rectPs == nullptr || gradientRectVs == nullptr ||
        gradientRectPs == nullptr || textVs == nullptr || textPs == nullptr ||
        imagePs == nullptr || gradientPs == nullptr)
    {
        return false;
    }

    HRESULT hr = m_device->CreateVertexShader(
        rectVs->GetBufferPointer(), rectVs->GetBufferSize(), nullptr, &m_rectVertexShader);
    if (SUCCEEDED(hr))
    {
        hr = m_device->CreatePixelShader(
            rectPs->GetBufferPointer(), rectPs->GetBufferSize(), nullptr, &m_rectPixelShader);
    }
    if (SUCCEEDED(hr))
    {
        hr = m_device->CreateVertexShader(gradientRectVs->GetBufferPointer(),
                                          gradientRectVs->GetBufferSize(), nullptr,
                                          &m_gradientRectVertexShader);
    }
    if (SUCCEEDED(hr))
    {
        hr = m_device->CreatePixelShader(gradientRectPs->GetBufferPointer(),
                                         gradientRectPs->GetBufferSize(), nullptr,
                                         &m_gradientRectPixelShader);
    }
    if (SUCCEEDED(hr))
    {
        hr = m_device->CreateVertexShader(
            textVs->GetBufferPointer(), textVs->GetBufferSize(), nullptr, &m_textVertexShader);
    }
    if (SUCCEEDED(hr))
    {
        hr = m_device->CreatePixelShader(
            textPs->GetBufferPointer(), textPs->GetBufferSize(), nullptr, &m_textPixelShader);
    }
    if (SUCCEEDED(hr))
    {
        hr = m_device->CreatePixelShader(
            imagePs->GetBufferPointer(), imagePs->GetBufferSize(), nullptr, &m_imagePixelShader);
    }
    if (SUCCEEDED(hr))
    {
        hr = m_device->CreatePixelShader(
            gradientPs->GetBufferPointer(), gradientPs->GetBufferSize(), nullptr,
            &m_gradientPixelShader);
    }
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: shader creation failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    const D3D11_INPUT_ELEMENT_DESC rectElements[] = {
        { "RECT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "PARAMS", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "PADDING", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
    };
    hr = m_device->CreateInputLayout(
        rectElements, static_cast<UINT>(std::size(rectElements)),
        rectVs->GetBufferPointer(), rectVs->GetBufferSize(), &m_rectInputLayout);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: rect input layout failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    const D3D11_INPUT_ELEMENT_DESC gradientRectElements[] = {
        { "RECT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "RECT", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "PARAMS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "COLOR", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "COLOR", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 80, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
        { "COLOR", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 96, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
    };
    hr = m_device->CreateInputLayout(
        gradientRectElements, static_cast<UINT>(std::size(gradientRectElements)),
        gradientRectVs->GetBufferPointer(), gradientRectVs->GetBufferSize(),
        &m_gradientRectInputLayout);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: gradient rect input layout failed (0x{:08X})",
                     static_cast<unsigned>(hr));
        return false;
    }

    const D3D11_INPUT_ELEMENT_DESC textElements[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    hr = m_device->CreateInputLayout(
        textElements, static_cast<UINT>(std::size(textElements)),
        textVs->GetBufferPointer(), textVs->GetBufferSize(), &m_textInputLayout);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: text input layout failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_BUFFER_DESC bufferDesc{};
    bufferDesc.ByteWidth = 16;
    bufferDesc.Usage = D3D11_USAGE_DYNAMIC;
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    hr = m_device->CreateBuffer(&bufferDesc, nullptr, &m_viewportBuffer);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: viewport buffer failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    return true;
}

bool UiRenderer::CreateStates()
{
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = D3D11_FILL_SOLID;
    rasterizerDesc.CullMode = D3D11_CULL_NONE;
    rasterizerDesc.FrontCounterClockwise = FALSE;
    rasterizerDesc.DepthClipEnable = TRUE;
    rasterizerDesc.ScissorEnable = TRUE;

    HRESULT hr = m_device->CreateRasterizerState(&rasterizerDesc, &m_rasterizerState);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: rasterizer state failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    D3D11_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].BlendEnable = TRUE;
    blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    hr = m_device->CreateBlendState(&blendDesc, &m_blendState);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: blend state failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    // 预乘 alpha 纹理：颜色分量已经乘过 alpha，混合时直接用 ONE。
    blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    hr = m_device->CreateBlendState(&blendDesc, &m_premultipliedBlendState);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: premultiplied blend state failed (0x{:08X})",
                      static_cast<unsigned>(hr));
        return false;
    }

    D3D11_SAMPLER_DESC samplerDesc{};
    samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    samplerDesc.MinLOD = 0.0f;
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
    hr = m_device->CreateSamplerState(&samplerDesc, &m_linearClampSampler);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: sampler state failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    // 最近纹素取样：放大查看画布时不插值，像素块保持清晰。
    samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    hr = m_device->CreateSamplerState(&samplerDesc, &m_pointClampSampler);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: point sampler state failed (0x{:08X})",
                      static_cast<unsigned>(hr));
        return false;
    }

    return true;
}

void UiRenderer::BeginFrame(uint32_t width, uint32_t height)
{
    m_width = width;
    m_height = height;
    m_rects.clear();
    m_gradientRects.clear();
    m_vertices.clear();
    m_commands.clear();
    m_clipStack.clear();
    m_clip = { 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height) };

    if (m_context == nullptr || m_viewportBuffer == nullptr)
    {
        return;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(m_context->Map(m_viewportBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        auto* data = static_cast<float*>(mapped.pData);
        data[0] = static_cast<float>(width);
        data[1] = static_cast<float>(height);
        data[2] = 0.0f;
        data[3] = 0.0f;
        m_context->Unmap(m_viewportBuffer.Get(), 0);
    }
}

void UiRenderer::PushClip(const Rect& rect)
{
    m_clipStack.push_back(m_clip);
    // 新裁剪只能收紧，不能越出外层；空交集会让后续命令整体被裁掉。
    m_clip = { std::max(m_clip.left, rect.left), std::max(m_clip.top, rect.top),
               std::min(m_clip.right, rect.right), std::min(m_clip.bottom, rect.bottom) };
}

void UiRenderer::PopClip()
{
    if (m_clipStack.empty())
    {
        m_clip = { 0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height) };
        return;
    }
    m_clip = m_clipStack.back();
    m_clipStack.pop_back();
}

void UiRenderer::EndFrame()
{
    // 少一次 PopClip 时后续绘制会被静默裁在外层矩形里，肉眼很难定位；
    // 在帧边界报一次，并让冒烟用例能通过 HadClipImbalance 直接断言。
    if (!m_clipStack.empty())
    {
        if (!m_clipImbalance)
        {
            SLG_LOG_ERROR("UiRenderer: clip stack not balanced at end of frame (depth {})",
                         m_clipStack.size());
        }
        m_clipImbalance = true;
        m_clipStack.clear();
        m_clip = { 0.0f, 0.0f, static_cast<float>(m_width), static_cast<float>(m_height) };
    }
    else
    {
        m_clipImbalance = false;
    }

    if (m_context == nullptr || !IsReady())
    {
        m_rects.clear();
        m_gradientRects.clear();
        m_vertices.clear();
        m_commands.clear();
        return;
    }

    UploadRects();
    UploadGradientRects();
    UploadText();

    ID3D11Buffer* viewportBuffer = m_viewportBuffer.Get();
    m_context->VSSetConstantBuffers(0, 1, &viewportBuffer);
    m_context->PSSetConstantBuffers(0, 1, &viewportBuffer);
    ID3D11SamplerState* activeSampler = m_linearClampSampler.Get();
    m_context->PSSetSamplers(0, 1, &activeSampler);
    ID3D11BlendState* activeBlendState = m_blendState.Get();
    m_context->OMSetBlendState(activeBlendState, nullptr, 0xFFFFFFFF);
    m_context->RSSetState(m_rasterizerState.Get());
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const UINT rectStride = static_cast<UINT>(sizeof(RectInstance));
    const UINT gradientRectStride = static_cast<UINT>(sizeof(GradientRectInstance));
    const UINT textStride = static_cast<UINT>(sizeof(TextVertex));
    UINT vertexOffset = 0;

    for (const DrawCommand& command : m_commands)
    {
        const LONG maxX = static_cast<LONG>(m_width);
        const LONG maxY = static_cast<LONG>(m_height);
        const D3D11_RECT scissor{
            std::clamp(static_cast<LONG>(std::floor(command.clip.left)), 0L, maxX),
            std::clamp(static_cast<LONG>(std::floor(command.clip.top)), 0L, maxY),
            std::clamp(static_cast<LONG>(std::ceil(command.clip.right)), 0L, maxX),
            std::clamp(static_cast<LONG>(std::ceil(command.clip.bottom)), 0L, maxY),
        };
        if (scissor.right <= scissor.left || scissor.bottom <= scissor.top)
        {
            continue;
        }
        m_context->RSSetScissorRects(1, &scissor);

        // 最近纹素取样的命令单独切一次采样器：放大画布时像素块不被双线性插值糊掉。
        const bool nearestSampling = command.mode == TextureMode::ColorNearest ||
                                     command.mode == TextureMode::ColorPremultipliedNearest;
        ID3D11SamplerState* commandSampler =
            nearestSampling ? m_pointClampSampler.Get() : m_linearClampSampler.Get();
        if (commandSampler != activeSampler && commandSampler != nullptr)
        {
            m_context->PSSetSamplers(0, 1, &commandSampler);
            activeSampler = commandSampler;
        }

        ID3D11BlendState* commandBlendState =
            command.mode == TextureMode::ColorPremultiplied ||
                    command.mode == TextureMode::ColorPremultipliedNearest
                ? m_premultipliedBlendState.Get()
                : m_blendState.Get();
        if (commandBlendState != activeBlendState)
        {
            m_context->OMSetBlendState(commandBlendState, nullptr, 0xFFFFFFFF);
            activeBlendState = commandBlendState;
        }

        if (command.kind == CommandKind::Rects)
        {
            if (m_rectBuffer == nullptr)
            {
                continue;
            }
            m_context->IASetInputLayout(m_rectInputLayout.Get());
            m_context->VSSetShader(m_rectVertexShader.Get(), nullptr, 0);
            m_context->PSSetShader(m_rectPixelShader.Get(), nullptr, 0);
            ID3D11Buffer* buffer = m_rectBuffer.Get();
            UINT stride = rectStride;
            m_context->IASetVertexBuffers(0, 1, &buffer, &stride, &vertexOffset);
            m_context->DrawInstanced(6, static_cast<UINT>(command.count), 0,
                                     static_cast<UINT>(command.first));
        }
        else if (command.kind == CommandKind::GradientRects)
        {
            if (m_gradientRectBuffer == nullptr)
            {
                continue;
            }
            m_context->IASetInputLayout(m_gradientRectInputLayout.Get());
            m_context->VSSetShader(m_gradientRectVertexShader.Get(), nullptr, 0);
            m_context->PSSetShader(m_gradientRectPixelShader.Get(), nullptr, 0);
            ID3D11Buffer* buffer = m_gradientRectBuffer.Get();
            UINT stride = gradientRectStride;
            m_context->IASetVertexBuffers(0, 1, &buffer, &stride, &vertexOffset);
            m_context->DrawInstanced(6, static_cast<UINT>(command.count), 0,
                                     static_cast<UINT>(command.first));
        }
        else
        {
            if (m_textBuffer == nullptr)
            {
                continue;
            }
            m_context->IASetInputLayout(m_textInputLayout.Get());
            m_context->VSSetShader(m_textVertexShader.Get(), nullptr, 0);
            ID3D11PixelShader* pixelShader = m_textPixelShader.Get();
            if (command.mode == TextureMode::Color ||
                command.mode == TextureMode::ColorPremultiplied ||
                command.mode == TextureMode::ColorNearest ||
                command.mode == TextureMode::ColorPremultipliedNearest)
            {
                pixelShader = m_imagePixelShader.Get();
            }
            else if (command.mode == TextureMode::Solid)
            {
                pixelShader = m_gradientPixelShader.Get();
            }
            m_context->PSSetShader(pixelShader, nullptr, 0);
            ID3D11Buffer* buffer = m_textBuffer.Get();
            UINT stride = textStride;
            m_context->IASetVertexBuffers(0, 1, &buffer, &stride, &vertexOffset);
            m_context->PSSetShaderResources(0, 1, &command.texture);
            m_context->Draw(static_cast<UINT>(command.count), static_cast<UINT>(command.first));
        }
    }

    m_rects.clear();
    m_gradientRects.clear();
    m_vertices.clear();
    m_commands.clear();
}

void UiRenderer::FillRect(const Rect& rect, const Color& color)
{
    FillRoundedRect(rect, 0.0f, color);
}

void UiRenderer::FillRoundedRect(const Rect& rect, float radius, const Color& color)
{
    PushRoundRect(rect, 0.0f, radius, 0.0f, color);
}

void UiRenderer::StrokeRoundedRect(const Rect& rect, float radius, float thickness, const Color& color)
{
    if (thickness <= 0.0f)
    {
        return;
    }
    PushRoundRect(rect, 0.0f, radius, thickness, color);
}

void UiRenderer::FillRotatedRoundRect(const Rect& rect, float angle, float radius,
                                      const Color& color)
{
    PushRoundRect(rect, angle, radius, 0.0f, color);
}

void UiRenderer::StrokeRotatedRoundRect(const Rect& rect, float angle, float radius,
                                        float thickness, const Color& color)
{
    if (thickness <= 0.0f)
    {
        return;
    }
    PushRoundRect(rect, angle, radius, thickness, color);
}

void UiRenderer::PushRoundRect(const Rect& rect, float angle, float radius, float border,
                               const Color& color)
{
    if (rect.IsEmpty())
    {
        return;
    }

    RectInstance instance;
    instance.left = rect.left;
    instance.top = rect.top;
    instance.right = rect.right;
    instance.bottom = rect.bottom;
    instance.radius = radius;
    instance.border = border;
    instance.padding0 = angle;
    instance.color = color;

    m_rects.push_back(instance);
    if (!m_commands.empty() && m_commands.back().kind == CommandKind::Rects &&
        SameClip(m_commands.back().clip, m_clip))
    {
        m_commands.back().count += 1;
    }
    else
    {
        m_commands.push_back({ CommandKind::Rects, m_rects.size() - 1, 1, nullptr, TextureMode::Mask, m_clip });
    }
}

void UiRenderer::DrawMaskQuad(const Rect& destination, const Rect& uv, const Color& color,
                              TextureHandle texture)
{
    PushTextureQuad(destination, QuadUv{ { uv.left, uv.right, uv.left, uv.right },
                                        { uv.top, uv.top, uv.bottom, uv.bottom } },
                    color, texture != nullptr ? texture->View() : nullptr, TextureMode::Mask);
}

void UiRenderer::DrawImageQuad(const Rect& destination, const Rect& uv, const Color& color,
                               TextureHandle texture)
{
    PushTextureQuad(destination, QuadUv{ { uv.left, uv.right, uv.left, uv.right },
                                        { uv.top, uv.top, uv.bottom, uv.bottom } },
                    color, texture != nullptr ? texture->View() : nullptr, TextureMode::Color);
}

void UiRenderer::DrawImageQuadCorners(const Rect& destination, const QuadUv& uv,
                                      const Color& color, TextureHandle texture,
                                      TextureSampling sampling)
{
    PushTextureQuad(destination, uv, color, texture != nullptr ? texture->View() : nullptr,
                    sampling == TextureSampling::Nearest ? TextureMode::ColorNearest
                                                         : TextureMode::Color);
}

void UiRenderer::DrawImageQuadPremultiplied(const Rect& destination, const Rect& uv,
                                            const Color& color, TextureHandle texture)
{
    PushTextureQuad(destination, QuadUv{ { uv.left, uv.right, uv.left, uv.right },
                                        { uv.top, uv.top, uv.bottom, uv.bottom } },
                    color, texture != nullptr ? texture->View() : nullptr,
                    TextureMode::ColorPremultiplied);
}

void UiRenderer::DrawImageQuadCornersPremultiplied(const Rect& destination, const QuadUv& uv,
                                                   const Color& color, TextureHandle texture,
                                                   TextureSampling sampling)
{
    PushTextureQuad(destination, uv, color, texture != nullptr ? texture->View() : nullptr,
                    sampling == TextureSampling::Nearest
                        ? TextureMode::ColorPremultipliedNearest
                        : TextureMode::ColorPremultiplied);
}

void UiRenderer::FillGradientQuad(const Rect& rect, const Color& topLeft, const Color& topRight,
                                  const Color& bottomLeft, const Color& bottomRight)
{
    if (rect.IsEmpty())
    {
        return;
    }

    // 两个三角形拼一个矩形，颜色写在顶点上，插值由光栅化完成。
    const TextVertex vertices[6] = {
        { rect.left, rect.top, 0.0f, 0.0f, topLeft },
        { rect.right, rect.top, 0.0f, 0.0f, topRight },
        { rect.left, rect.bottom, 0.0f, 0.0f, bottomLeft },
        { rect.right, rect.top, 0.0f, 0.0f, topRight },
        { rect.right, rect.bottom, 0.0f, 0.0f, bottomRight },
        { rect.left, rect.bottom, 0.0f, 0.0f, bottomLeft },
    };

    const size_t first = m_vertices.size();
    m_vertices.insert(m_vertices.end(), std::begin(vertices), std::end(vertices));

    // 相邻同批且同裁剪区的纯顶点色矩形合成一条命令：它们共用同一个着色器，
    // 也不需要绑定纹理。
    if (!m_commands.empty() && m_commands.back().kind == CommandKind::Texture &&
        m_commands.back().texture == nullptr &&
        m_commands.back().mode == TextureMode::Solid && SameClip(m_commands.back().clip, m_clip))
    {
        m_commands.back().count += std::size(vertices);
    }
    else
    {
        m_commands.push_back({ CommandKind::Texture, first, std::size(vertices), nullptr,
                               TextureMode::Solid, m_clip });
    }
}

void UiRenderer::PushTextureQuad(const Rect& destination, const QuadUv& uv, const Color& color,
                                 ID3D11ShaderResourceView* texture, TextureMode mode)
{
    if (texture == nullptr || destination.IsEmpty())
    {
        return;
    }

    const TextVertex vertices[6] = {
        { destination.left, destination.top, uv.u[0], uv.v[0], color },
        { destination.right, destination.top, uv.u[1], uv.v[1], color },
        { destination.left, destination.bottom, uv.u[2], uv.v[2], color },
        { destination.right, destination.top, uv.u[1], uv.v[1], color },
        { destination.right, destination.bottom, uv.u[3], uv.v[3], color },
        { destination.left, destination.bottom, uv.u[2], uv.v[2], color },
    };

    const size_t first = m_vertices.size();
    m_vertices.insert(m_vertices.end(), std::begin(vertices), std::end(vertices));

    if (!m_commands.empty() && m_commands.back().kind == CommandKind::Texture &&
        m_commands.back().texture == texture && m_commands.back().mode == mode &&
        SameClip(m_commands.back().clip, m_clip))
    {
        m_commands.back().count += std::size(vertices);
    }
    else
    {
        m_commands.push_back(
            { CommandKind::Texture, first, std::size(vertices), texture, mode, m_clip });
    }
}

void UiRenderer::FillGradientRoundRect(const Rect& rect, float radius, const Color& topLeft,
                                       const Color& topRight, const Color& bottomLeft,
                                       const Color& bottomRight)
{
    FillGradientRoundRect(rect, rect, radius, topLeft, topRight, bottomLeft, bottomRight);
}

void UiRenderer::FillGradientRoundRect(const Rect& rect, const Rect& clipRect, float radius,
                                       const Color& topLeft, const Color& topRight,
                                       const Color& bottomLeft, const Color& bottomRight)
{
    if (rect.IsEmpty() || clipRect.IsEmpty())
    {
        return;
    }
    PushGradientRect(rect, clipRect, radius, topLeft, topRight, bottomLeft, bottomRight);
}

void UiRenderer::PushGradientRect(const Rect& rect, const Rect& clipRect, float radius,
                                  const Color& topLeft, const Color& topRight,
                                  const Color& bottomLeft, const Color& bottomRight)
{
    GradientRectInstance instance;
    instance.left = rect.left;
    instance.top = rect.top;
    instance.right = rect.right;
    instance.bottom = rect.bottom;
    instance.clipLeft = clipRect.left;
    instance.clipTop = clipRect.top;
    instance.clipRight = clipRect.right;
    instance.clipBottom = clipRect.bottom;
    instance.params0 = radius;
    instance.topLeft = topLeft;
    instance.topRight = topRight;
    instance.bottomLeft = bottomLeft;
    instance.bottomRight = bottomRight;

    const size_t first = m_gradientRects.size();
    m_gradientRects.push_back(instance);
    if (!m_commands.empty() && m_commands.back().kind == CommandKind::GradientRects &&
        SameClip(m_commands.back().clip, m_clip))
    {
        m_commands.back().count += 1;
    }
    else
    {
        m_commands.push_back({ CommandKind::GradientRects, first, 1, nullptr,
                               TextureMode::Mask, m_clip });
    }
}

bool UiRenderer::EnsureRectBuffer(size_t count)
{
    if (count <= m_rectCapacity)
    {
        return true;
    }

    size_t capacity = m_rectCapacity == 0 ? kInitialRectCapacity : m_rectCapacity;
    while (capacity < count)
    {
        capacity *= 2;
    }

    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = static_cast<UINT>(capacity * sizeof(RectInstance));
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    const HRESULT hr = m_device->CreateBuffer(&desc, nullptr, &buffer);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: rect buffer allocation failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    m_rectBuffer = buffer;
    m_rectCapacity = static_cast<uint32_t>(capacity);
    return true;
}

bool UiRenderer::EnsureGradientRectBuffer(size_t count)
{
    if (count <= m_gradientRectCapacity)
    {
        return true;
    }

    size_t capacity = m_gradientRectCapacity == 0 ? kInitialRectCapacity : m_gradientRectCapacity;
    while (capacity < count)
    {
        capacity *= 2;
    }

    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = static_cast<UINT>(capacity * sizeof(GradientRectInstance));
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    const HRESULT hr = m_device->CreateBuffer(&desc, nullptr, &buffer);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: gradient rect buffer allocation failed (0x{:08X})",
                     static_cast<unsigned>(hr));
        return false;
    }

    m_gradientRectBuffer = buffer;
    m_gradientRectCapacity = static_cast<uint32_t>(capacity);
    return true;
}

bool UiRenderer::EnsureTextBuffer(size_t count)
{
    if (count <= m_textCapacity)
    {
        return true;
    }

    size_t capacity = m_textCapacity == 0 ? kInitialTextCapacity : m_textCapacity;
    while (capacity < count)
    {
        capacity *= 2;
    }

    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = static_cast<UINT>(capacity * sizeof(TextVertex));
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;

    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    const HRESULT hr = m_device->CreateBuffer(&desc, nullptr, &buffer);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("UiRenderer: text buffer allocation failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    m_textBuffer = buffer;
    m_textCapacity = static_cast<uint32_t>(capacity);
    return true;
}

void UiRenderer::UploadRects()
{
    if (m_rects.empty() || !EnsureRectBuffer(m_rects.size()))
    {
        return;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(m_context->Map(m_rectBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        std::memcpy(mapped.pData, m_rects.data(), m_rects.size() * sizeof(RectInstance));
        m_context->Unmap(m_rectBuffer.Get(), 0);
    }
}

void UiRenderer::UploadGradientRects()
{
    if (m_gradientRects.empty() || !EnsureGradientRectBuffer(m_gradientRects.size()))
    {
        return;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(m_context->Map(m_gradientRectBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0,
                                 &mapped)))
    {
        std::memcpy(mapped.pData, m_gradientRects.data(),
                    m_gradientRects.size() * sizeof(GradientRectInstance));
        m_context->Unmap(m_gradientRectBuffer.Get(), 0);
    }
}

void UiRenderer::UploadText()
{
    if (m_vertices.empty() || !EnsureTextBuffer(m_vertices.size()))
    {
        return;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(m_context->Map(m_textBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
    {
        std::memcpy(mapped.pData, m_vertices.data(), m_vertices.size() * sizeof(TextVertex));
        m_context->Unmap(m_textBuffer.Get(), 0);
    }
}

} // namespace gfx
