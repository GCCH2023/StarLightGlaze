#pragma once

#include "gfx/Types.h"

#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <cstdint>

namespace gfx
{

// 可由 CPU 增量更新的 2D 纹理，供画布图层等动态位图使用。
class Texture2D final
{
public:
    Texture2D() = default;
    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;

    bool Initialize(ID3D11Device* device, uint32_t width, uint32_t height, DXGI_FORMAT format);
    void Shutdown() noexcept;

    // 上传 region（纹理内像素坐标）范围内的数据，rowPitch 为整行字节数。
    void Update(ID3D11DeviceContext* context, const void* pixels, uint32_t rowPitch,
                const Rect& region);
    // 同上，但来源数据从 pixels 的 (sourceLeft, sourceTop) 开始：
    // 瓦片纹理只覆盖文档的一角，纹理坐标与文档坐标不再重合。
    void UpdateOffset(ID3D11DeviceContext* context, const void* pixels, uint32_t rowPitch,
                      const Rect& region, int sourceLeft, int sourceTop);
    // 直通 alpha 像素在上传前预乘，避免画布缩放/高 DPI 采样时透明黑渗进边缘。
    void UpdatePremultiplied(ID3D11DeviceContext* context, const void* pixels, uint32_t rowPitch,
                             const Rect& region);
    void UpdateOffsetPremultiplied(ID3D11DeviceContext* context, const void* pixels,
                                   uint32_t rowPitch, const Rect& region, int sourceLeft,
                                   int sourceTop);

    ID3D11ShaderResourceView* View() const noexcept { return m_view.Get(); }
    bool IsReady() const noexcept { return m_texture != nullptr; }
    uint32_t Width() const noexcept { return m_width; }
    uint32_t Height() const noexcept { return m_height; }

private:
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_view;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
};

} // namespace gfx
