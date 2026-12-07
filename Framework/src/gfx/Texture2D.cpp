#include "gfx/Texture2D.h"

#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace gfx
{

bool Texture2D::Initialize(ID3D11Device* device, uint32_t width, uint32_t height,
                           DXGI_FORMAT format)
{
    if (device == nullptr || width == 0 || height == 0)
    {
        return false;
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = format;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    // 先建好新资源再换掉旧的：重建失败时原纹理仍可用，调用方不必回滚画布。
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    HRESULT hr = device->CreateTexture2D(&desc, nullptr, &texture);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("Texture2D: create {}x{} failed (0x{:08X})", width, height,
                     static_cast<unsigned>(hr));
        return false;
    }

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    hr = device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    if (FAILED(hr))
    {
        SLG_LOG_ERROR("Texture2D: view creation failed (0x{:08X})", static_cast<unsigned>(hr));
        return false;
    }

    Shutdown();
    m_texture = texture;
    m_view = view;
    m_width = width;
    m_height = height;
    return true;
}

void Texture2D::Shutdown() noexcept
{
    m_view.Reset();
    m_texture.Reset();
    m_width = 0;
    m_height = 0;
}

void Texture2D::Update(ID3D11DeviceContext* context, const void* pixels, uint32_t rowPitch,
                       const Rect& region)
{
    UpdateOffset(context, pixels, rowPitch, region,
                 static_cast<int>(std::floor(region.left)),
                 static_cast<int>(std::floor(region.top)));
}

void Texture2D::UpdateOffset(ID3D11DeviceContext* context, const void* pixels, uint32_t rowPitch,
                             const Rect& region, int sourceLeft, int sourceTop)
{
    if (!IsReady() || context == nullptr || pixels == nullptr)
    {
        return;
    }

    const int rawLeft = static_cast<int>(std::floor(region.left));
    const int rawTop = static_cast<int>(std::floor(region.top));
    const int left = std::clamp(rawLeft, 0, static_cast<int>(m_width));
    const int top = std::clamp(rawTop, 0, static_cast<int>(m_height));
    const int right = std::clamp(static_cast<int>(std::ceil(region.right)), 0,
                                 static_cast<int>(m_width));
    const int bottom = std::clamp(static_cast<int>(std::ceil(region.bottom)), 0,
                                  static_cast<int>(m_height));
    if (right <= left || bottom <= top)
    {
        return;
    }

    D3D11_BOX box{};
    box.left = static_cast<UINT>(left);
    box.top = static_cast<UINT>(top);
    box.front = 0;
    box.right = static_cast<UINT>(right);
    box.bottom = static_cast<UINT>(bottom);
    box.back = 1;

    // 夹取后纹理内坐标可能移了一点，来源跟着移同样的距离。
    const int originLeft = sourceLeft + (left - rawLeft);
    const int originTop = sourceTop + (top - rawTop);
    const auto* base = static_cast<const uint8_t*>(pixels);
    const uint8_t* source = base + static_cast<size_t>(std::max(originTop, 0)) * rowPitch +
                            static_cast<size_t>(std::max(originLeft, 0)) * 4;
    context->UpdateSubresource(m_texture.Get(), 0, &box, source, rowPitch, 0);
}

void Texture2D::UpdatePremultiplied(ID3D11DeviceContext* context, const void* pixels,
                                    uint32_t rowPitch, const Rect& region)
{
    UpdateOffsetPremultiplied(context, pixels, rowPitch, region,
                              static_cast<int>(std::floor(region.left)),
                              static_cast<int>(std::floor(region.top)));
}

void Texture2D::UpdateOffsetPremultiplied(ID3D11DeviceContext* context, const void* pixels,
                                          uint32_t rowPitch, const Rect& region, int sourceLeft,
                                          int sourceTop)
{
    if (!IsReady() || context == nullptr || pixels == nullptr)
    {
        return;
    }

    const int rawLeft = static_cast<int>(std::floor(region.left));
    const int rawTop = static_cast<int>(std::floor(region.top));
    const int left = std::clamp(rawLeft, 0, static_cast<int>(m_width));
    const int top = std::clamp(rawTop, 0, static_cast<int>(m_height));
    const int right = std::clamp(static_cast<int>(std::ceil(region.right)), 0,
                                 static_cast<int>(m_width));
    const int bottom = std::clamp(static_cast<int>(std::ceil(region.bottom)), 0,
                                  static_cast<int>(m_height));
    if (right <= left || bottom <= top)
    {
        return;
    }

    const int originLeft = sourceLeft + (left - rawLeft);
    const int originTop = sourceTop + (top - rawTop);
    const int width = right - left;
    const int height = bottom - top;
    const auto* base = static_cast<const uint8_t*>(pixels);
    std::vector<uint8_t> premultiplied(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    for (int row = 0; row < height; ++row)
    {
        const uint8_t* source =
            base + static_cast<size_t>(std::max(originTop, 0) + row) * rowPitch +
            static_cast<size_t>(std::max(originLeft, 0)) * 4;
        uint8_t* destination = premultiplied.data() + static_cast<size_t>(row) * width * 4;
        for (int column = 0; column < width; ++column)
        {
            const uint32_t alpha = source[column * 4 + 3];
            destination[column * 4 + 0] =
                static_cast<uint8_t>((static_cast<uint32_t>(source[column * 4 + 0]) * alpha + 127) / 255);
            destination[column * 4 + 1] =
                static_cast<uint8_t>((static_cast<uint32_t>(source[column * 4 + 1]) * alpha + 127) / 255);
            destination[column * 4 + 2] =
                static_cast<uint8_t>((static_cast<uint32_t>(source[column * 4 + 2]) * alpha + 127) / 255);
            destination[column * 4 + 3] = static_cast<uint8_t>(alpha);
        }
    }

    // 临时缓冲从区域左上角开始，纹理内坐标 left/top 对应它的 (0,0)。
    UpdateOffset(context, premultiplied.data(), static_cast<uint32_t>(width * 4),
                 { static_cast<float>(left), static_cast<float>(top),
                   static_cast<float>(right), static_cast<float>(bottom) },
                 0, 0);
}

} // namespace gfx
