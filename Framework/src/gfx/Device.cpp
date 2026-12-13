#include "gfx/Device.h"

#include "core/Log.h"
#include "core/Text.h"

#include <d3d11.h>
#include <dxgi1_3.h>

#include <iterator>

namespace gfx
{

bool Device::Initialize()
{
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

    SLG_LOG_INFO("D3D11 device created, feature level 0x{:X}", static_cast<unsigned>(featureLevel));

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

    return true;
}

void Device::Shutdown() noexcept
{
    if (m_context != nullptr)
    {
        m_context->ClearState();
        m_context->Flush();
    }
    m_context.Reset();
    m_device.Reset();
}

} // namespace gfx
