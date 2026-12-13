#pragma once

#include "gfx/Types.h"

#include <Windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <cstdint>

namespace gfx
{

class Device;

// 一个顶层窗口的 flip-model 交换链与后台缓冲视图。
// 只负责呈现：清屏、视口、尺寸与 Present；设备与上下文来自 Device，
// 所以同一块设备可以换到另一块呈现目标上而不受影响。
class SwapChain final
{
public:
    SwapChain() = default;
    SwapChain(const SwapChain&) = delete;
    SwapChain& operator=(const SwapChain&) = delete;

    bool Initialize(Device& device, NativeWindow window, uint32_t width, uint32_t height);
    void Shutdown() noexcept;

    bool Resize(uint32_t width, uint32_t height);
    bool BeginFrame(const Color& clearColor);
    bool Present();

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
