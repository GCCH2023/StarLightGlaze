#pragma once

#include <d3d11.h>
#include <wrl/client.h>

namespace gfx
{

// D3D11 设备层：只管设备与立即上下文，不碰窗口与呈现目标。
// 交换链、后台缓冲视图与 Present 在 SwapChain 里，换呈现目标时不必重建设备。
class Device final
{
public:
    Device() = default;
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    bool Initialize();
    void Shutdown() noexcept;

    ID3D11Device* Handle() const noexcept { return m_device.Get(); }
    ID3D11DeviceContext* Context() const noexcept { return m_context.Get(); }
    bool IsReady() const noexcept { return m_device != nullptr && m_context != nullptr; }

private:
    Microsoft::WRL::ComPtr<ID3D11Device> m_device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
};

} // namespace gfx
