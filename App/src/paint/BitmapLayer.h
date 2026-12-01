#pragma once

#include "gfx/Types.h"
#include "paint/Brush.h"
#include "paint/TextureMap.h"

#include <cstdint>
#include <vector>

namespace paint
{

class SelectionMask;

// CPU 端 RGBA8 位图图层（直通 alpha），笔刷以软边圆点叠加，按需记录脏矩形。
class BitmapLayer final
{
public:
    BitmapLayer() = default;
    BitmapLayer(const BitmapLayer&) = delete;
    BitmapLayer& operator=(const BitmapLayer&) = delete;

    bool Reset(int width, int height);
    void Clear();
    // 只清一块区域，其余内容不动。局部重画时用，避免整幅清零。
    void ClearArea(int left, int top, int right, int bottom);

    int Width() const noexcept { return m_width; }
    int Height() const noexcept { return m_height; }
    const uint8_t* Pixels() const noexcept { return m_pixels.data(); }
    // 载入图像时整幅写入；调用方保证数据长度与当前尺寸一致。
    uint8_t* WritablePixels() noexcept { return m_pixels.data(); }
    uint32_t RowPitch() const noexcept { return static_cast<uint32_t>(m_width) * 4; }

    // 局部缓冲的取样原点：PixelColorAt 收到的文档坐标先减去它再查像素。
    // 普通图层保持 (0,0)；落笔备份只保存一笔覆盖的区域，靠原点把文档坐标
    // 映射回自己的局部缓冲，取色来源仍能按文档坐标采样。
    void SetOrigin(int originX, int originY) noexcept
    {
        m_originX = originX;
        m_originY = originY;
    }
    int OriginX() const noexcept { return m_originX; }
    int OriginY() const noexcept { return m_originY; }

    // 把局部缓冲扩展到覆盖文档坐标 [left, top, right, bottom)，保留已有内容，
    // 新露出的像素从 source 的相同文档坐标复制（调用方保证这些位置还没被本笔改过）。
    // 分配失败返回 false，原缓冲与原点保持不变。
    bool GrowTo(int left, int top, int right, int bottom, const BitmapLayer& source);

    // pressure 是这一段落笔的归一化笔压，缺省满压即鼠标。
    // tip/paper 可空；纹理强度为 0 时即使传入也不参与计算。
    // pickup 记录一笔内携带的取色；sampleFrom 是取色来源（通常是落笔前的整层备份），
    // 为空时读当前图层像素。两者用于混色与色延伸。
    // selection 非空时按掩码覆盖率衰减落笔强度，选区外不产生像素变化。
    void Dab(float x, float y, const Brush& brush, bool erase, float pressure = 1.0f,
             const TextureMap* tip = nullptr, const TextureMap* paper = nullptr,
             PickupColor* pickup = nullptr, const BitmapLayer* sampleFrom = nullptr,
             const SelectionMask* selection = nullptr);
    // 从上一个采样点到当前点按笔刷间距连续落笔。
    void StrokeTo(float fromX, float fromY, float toX, float toY, const Brush& brush, bool erase,
                  float pressure = 1.0f, const TextureMap* tip = nullptr,
                  const TextureMap* paper = nullptr, PickupColor* pickup = nullptr,
                  const BitmapLayer* sampleFrom = nullptr,
                  const SelectionMask* selection = nullptr);

    // 返回自上次调用以来改动过的像素范围，并清除记录。
    gfx::Rect TakeDirty();
    // 缩略图专用脏区：与 TakeDirty 互不影响。画布上传会取走 TakeDirty，
    // 缩略图缓存也要知道"哪里变了"，两条消费线不能互相抢。
    gfx::Rect TakeThumbnailDirty();

    // 内容版本号：任何一次像素写入都会自增。脏矩形会被取走，版本号不会——
    // 缩略图这类"只在变了才重算"的缓存用它与上次的值比较，不必猜。
    uint32_t Revision() const noexcept { return m_revision; }

    // 整幅复制：尺寸不同时按来源尺寸重新分配。用于落笔前的备份。
    bool CopyFrom(const BitmapLayer& source);
    // 取一块矩形区域（像素坐标，右下开区间）。越界部分被夹取，
    // 返回的缓冲按夹取后的尺寸逐行紧密排列；空区域返回空。
    std::vector<uint8_t> ReadArea(int left, int top, int right, int bottom) const;
    // 写回一块矩形区域，data 的排列必须与同参数的 ReadArea 一致。
    void WriteArea(int left, int top, int right, int bottom, const uint8_t* data);
    // 同上，但来源是另一张整幅位图：按 sourcePitch 逐行取，省掉中间缓冲。
    void WriteAreaFrom(int left, int top, int right, int bottom, const uint8_t* source,
                       uint32_t sourcePitch);
    // 把区域并入脏矩形（写回历史补丁后让纹理重新上传）。
    void MarkDirtyArea(int left, int top, int right, int bottom);

private:
    void MarkDirty(int left, int top, int right, int bottom);
    // 单个像素与白底合成后的颜色；越界返回白色，供混色取色使用。
    gfx::Color PixelColorAt(int pixelX, int pixelY) const noexcept;

    std::vector<uint8_t> m_pixels;
    int m_width = 0;
    int m_height = 0;
    // 局部缓冲在文档坐标里的左上角；普通图层恒为 (0,0)。
    int m_originX = 0;
    int m_originY = 0;
    uint32_t m_revision = 0;
    bool m_hasDirty = false;
    int m_dirtyLeft = 0;
    int m_dirtyTop = 0;
    int m_dirtyRight = 0;
    int m_dirtyBottom = 0;
    bool m_hasThumbnailDirty = false;
    int m_thumbnailDirtyLeft = 0;
    int m_thumbnailDirtyTop = 0;
    int m_thumbnailDirtyRight = 0;
    int m_thumbnailDirtyBottom = 0;
};

// 把整层等比缩进 extent×extent 的正方形里，居中、四周留透明边，返回 RGBA8（逐行紧密）。
// 非正方形画布不会被拉扁；每格取 4×4 个采样点：颜色按 alpha 预乘求平均（免得透明区
// 把颜色拉黑），alpha 取格内峰值（免得一条细线被平均成看不见）。
std::vector<uint8_t> MakeThumbnail(const BitmapLayer& source, int extent);

// 只重算缩略图里与文档矩形 [left, top, right, bottom) 相交的格子，其余保持不变。
// target 必须是同一来源、同一 extent 由 MakeThumbnail 生成的缓冲。返回本次重算的
// 缩略图范围（像素坐标，右下开区间），空表示没有格子受影响。sampledCells 可选，
// 返回实际重采样的格子数，供自检确认小改动没有退化成整幅重算。
gfx::Rect UpdateThumbnailRegion(const BitmapLayer& source, int extent, int left, int top,
                                int right, int bottom, std::vector<uint8_t>& target,
                                int* sampledCells = nullptr);

} // namespace paint
