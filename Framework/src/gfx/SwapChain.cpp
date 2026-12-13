#include "gfx/SwapChain.h"

#include "core/Log.h"
#include "gfx/Device.h"

namespace gfx
{
namespace
{
    constexpr DXGI_FORMAT kSwapChainFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
}

bool SwapChain::Initialize(Device& device, NativeWindow window, uint32_t width, uint32_t height)
{
    if (!device.IsReady() || window.handle == nullptr || width == 0 || height == 0)
    {
        return false;
    }

    m_device = device.Handle();
    m_context = device.Context();

    UINT factoryFlags = 0;
#ifdef _DEBUG
    factoryFlags = DXGI_CREATE_FACTORY_DEBUG;
#endif
    Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
    HRESULT hr = CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&factory));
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

    const auto nativeWindow = static_cast<HWND>(window.handle);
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

    SLG_LOG_INFO("swap chain created: {}x{}, flip-discard, B8G8R8A8_UNORM", width, height);

    return CreateRenderTarget();
}

void SwapChain::Shutdown() noexcept
{
    m_renderTarget.Reset();
    m_swapChain.Reset();
    m_context.Reset();
    m_device.Reset();
    m_width = 0;
    m_height = 0;
}

bool SwapChain::CreateRenderTarget()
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

bool SwapChain::Resize(uint32_t width, uint32_t height)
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

bool SwapChain::BeginFrame(const Color& clearColor)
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

bool SwapChain::Present()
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
