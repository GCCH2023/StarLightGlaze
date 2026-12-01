#pragma once

#include "gfx/Types.h"

#include <Windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <cstdint>

namespace gfx
{

// 一个顶层窗口对应的 D3D11 设备与 flip-model 交换链。
class D3DContext final
{
public:
    D3DContext() = default;
    D3DContext(const D3DContext&) = delete;
    D3DContext& operator=(const D3DContext&) = delete;

    bool Initialize(NativeWindow window, uint32_t width, uint32_t height);
    void Shutdown() noexcept;

    bool Resize(uint32_t width, uint32_t height);
    bool BeginFrame(const Color& clearColor);
    bool Present();

    ID3D11Device* Device() const noexcept { return m_device.Get(); }
    ID3D11DeviceContext* Context() const noexcept { return m_context.Get(); }
    uint32_t Width() const noexcept { return m_width; }
    uint32_t Height() const noexcept { return m_height; }
    bool IsReady() const noexcept { return m_renderTarget != nullptr; }

private:
    bool CreateRenderTarget();

    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_renderTarget;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
};

} // namespace gfx
