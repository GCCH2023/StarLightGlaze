#include "gfx/D3DContext.h"

#include "core/Log.h"
#include "core/Text.h"

#include <d3d11.h>
#include <dxgi1_3.h>

#include <iterator>

namespace gfx
{
namespace
{
    constexpr DXGI_FORMAT kSwapChainFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
}

bool D3DContext::Initialize(NativeWindow window, uint32_t width, uint32_t height)
{
    const auto nativeWindow = static_cast<HWND>(window.handle);
    UINT deviceFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
    deviceFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    const D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;

    HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, deviceFlags,
        featureLevels, static_cast<UINT>(std::size(featureLevels)), D3D11_SDK_VERSION,
        &m_device, &featureLevel, &m_context);

    if (FAILED(hr) && (deviceFlags & D3D11_CREATE_DEVICE_DEBUG) != 0)
    {
        SLG_LOG_WARN("D3D11 debug layer unavailable (0x{:08X}), retrying without it", static_cast<unsigned>(hr));
        deviceFlags &= ~static_cast<UINT>(D3D11_CREATE_DEVICE_DEBUG);
        hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, deviceFlags,
            featureLevels, static_cast<UINT>(std::size(featureLevels)), D3D11_SDK_VERSION,
            &m_device, &featureLevel, &m_context);
    }

    if (FAILED(hr) || m_device == nullptr || m_context == nullptr)
    {
        SLG_LOG_ERROR("D3D11CreateDevice failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    hr = m_device.As(&dxgiDevice);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("IDXGIDevice unavailable (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    hr = dxgiDevice->GetAdapter(&adapter);
    if (SUCCEEDED(hr) && adapter != nullptr)
    {
        DXGI_ADAPTER_DESC description{};
        if (SUCCEEDED(adapter->GetDesc(&description)))
        {
            SLG_LOG_INFO("display adapter: {} ({} MB dedicated video memory)",
                        core::ToUtf8(description.Description),
                        static_cast<unsigned>(description.DedicatedVideoMemory / (1024 * 1024)));
        }
    }

    UINT factoryFlags = 0;
#ifdef _DEBUG
    factoryFlags = DXGI_CREATE_FACTORY_DEBUG;
#endif
    Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
    hr = CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&factory));
    if (FAILED(hr) && factoryFlags != 0)
    {
        SLG_LOG_WARN("DXGI debug factory unavailable (0x{:08X}), retrying without it", static_cast<unsigned>(hr));
        hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    }
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("CreateDXGIFactory2 failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    DXGI_SWAP_CHAIN_DESC1 swapChainDesc{};
    swapChainDesc.Width = width;
    swapChainDesc.Height = height;
    swapChainDesc.Format = kSwapChainFormat;
    swapChainDesc.Stereo = FALSE;
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.SampleDesc.Quality = 0;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.BufferCount = 2;
    swapChainDesc.Scaling = DXGI_SCALING_NONE;
    swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    swapChainDesc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    swapChainDesc.Flags = 0;

    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain;
    hr = factory->CreateSwapChainForHwnd(
        m_device.Get(), nativeWindow, &swapChainDesc, nullptr, nullptr, &swapChain);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("CreateSwapChainForHwnd failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    factory->MakeWindowAssociation(nativeWindow, DXGI_MWA_NO_ALT_ENTER);
    m_swapChain = swapChain;
    m_width = width;
    m_height = height;

    SLG_LOG_INFO("swap chain created: {}x{}, flip-discard, {}, feature level 0x{:X}",
                width, height, "B8G8R8A8_UNORM", static_cast<unsigned>(featureLevel));

    return CreateRenderTarget();
}

void D3DContext::Shutdown() noexcept
{
    if (m_context != nullptr)
    {
        m_context->ClearState();
        m_context->Flush();
    }
    m_renderTarget.Reset();
    m_swapChain.Reset();
    m_context.Reset();
    m_device.Reset();
    m_width = 0;
    m_height = 0;
}

bool D3DContext::CreateRenderTarget()
{
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = m_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("swap chain GetBuffer failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    hr = m_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &m_renderTarget);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("CreateRenderTargetView failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }
    return true;
}

bool D3DContext::Resize(uint32_t width, uint32_t height)
{
    if (m_swapChain == nullptr || width == 0 || height == 0)
    {
        return false;
    }
    if (width == m_width && height == m_height)
    {
        return true;
    }

    m_context->OMSetRenderTargets(0, nullptr, nullptr);
    m_renderTarget.Reset();

    const HRESULT hr = m_swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("swap chain resize to {}x{} failed (0x{:08X})", width, height, static_cast<unsigned>(hr));
        return false;
    }

    m_width = width;
    m_height = height;
    SLG_LOG_DEBUG("swap chain resized to {}x{}", width, height);
    return CreateRenderTarget();
}

bool D3DContext::BeginFrame(const Color& clearColor)
{
    if (m_renderTarget == nullptr)
    {
        return false;
    }

    const float color[4] = { clearColor.r, clearColor.g, clearColor.b, clearColor.a };
    m_context->ClearRenderTargetView(m_renderTarget.Get(), color);

    ID3D11RenderTargetView* renderTarget = m_renderTarget.Get();
    m_context->OMSetRenderTargets(1, &renderTarget, nullptr);

    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(m_width);
    viewport.Height = static_cast<float>(m_height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    m_context->RSSetViewports(1, &viewport);
    return true;
}

bool D3DContext::Present()
{
    if (m_swapChain == nullptr)
    {
        return false;
    }
    const HRESULT hr = m_swapChain->Present(1, 0);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("Present failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }
    return true;
}

} // namespace gfx
