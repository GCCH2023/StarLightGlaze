#pragma once

#include "gfx/Types.h"

#include <cstdint>
#include <memory>

// 公开头不依赖 d3d11.h：设备和上下文按不透明指针传进来，具体实现留在 .cpp。
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;

namespace gfx
{

class Texture2D;

// 纹理句柄：绘制接口只收它，不再出现图形 API 的视图类型。
// 句柄不透明、不拥有资源；生命周期归持有者（Application/UiHost），
// 只在绘制这一帧内有效。
using TextureHandle = const Texture2D*;

// 纹理像素格式：位图图层用 RGBA8，字形图集等覆盖率图用单通道 R8。
enum class TextureFormat
{
    Rgba8,
    R8,
};

// 可由 CPU 增量更新的 2D 纹理，供画布图层等动态位图使用。
class Texture2D final
{
public:
    Texture2D();
    ~Texture2D();
    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;

    bool Initialize(ID3D11Device* device, uint32_t width, uint32_t height,
                    TextureFormat format = TextureFormat::Rgba8);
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

    bool IsReady() const noexcept;
    uint32_t Width() const noexcept;
    uint32_t Height() const noexcept;

private:
    // 渲染器是唯一需要拿到后端视图的调用方：绘制入参用 TextureHandle，
    // 绑定资源时由它把句柄翻译成具体视图。
    friend class UiRenderer;
    ID3D11ShaderResourceView* View() const noexcept;

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace gfx
