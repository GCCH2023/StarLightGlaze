#pragma once

#include "app/Layer.h"
#include "gfx/Types.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace app
{

// 文档：元信息（尺寸、背景、名称、分辨率、来源文件）加图层树。
// 这是"当前打开的是什么文档"的唯一真值源，宿主不再散着一组 m_documentXxx 字段。
// 尺寸与图层像素必须保持一致，否则渲染会越界——两者收在同一个对象里，
// 才有地方安放这条不变量。
//
// 不依赖 ui::：多选集合（哪几行被选中）属于工具/选择状态，留在 ToolState。
class Document
{
public:
    using LayerList = std::vector<LayerItem>;

    Document() = default;
    Document(int width, int height) noexcept;

    // 列表顺序即叠放顺序；增删重排由调用方直接操作，本类只保证它与尺寸同生共死。
    LayerList& Layers() noexcept { return m_layers; }
    const LayerList& Layers() const noexcept { return m_layers; }

    // 当前可编辑层在 Layers() 里的下标；空文档时的取值没有意义，宿主建层后再确认。
    int ActiveLayer() const noexcept { return m_activeLayer; }
    void SetActiveLayer(int index) noexcept { m_activeLayer = index; }

    // 图层 id 分配器：id 在文档内唯一且不复用，删除后也不回收。
    uint32_t NextLayerNumber() const noexcept { return m_nextLayerNumber; }
    void SetNextLayerNumber(uint32_t value) noexcept;
    // 取一个新 id 并递增——自增的那一半不该由调用方各写一遍。
    uint32_t TakeNextLayerNumber() noexcept { return m_nextLayerNumber++; }

    int Width() const noexcept { return m_width; }
    int Height() const noexcept { return m_height; }
    // 成对设置：只改一半会让画布与已有图层像素对不上。
    void SetSize(int width, int height) noexcept;

    const gfx::Color& Background() const noexcept { return m_background; }
    void SetBackground(const gfx::Color& color) noexcept { m_background = color; }

    const std::wstring& Name() const noexcept { return m_name; }
    void SetName(std::wstring name) { m_name = std::move(name); }

    int Resolution() const noexcept { return m_resolution; }
    // 0 像素/英寸，1 像素/厘米。
    int ResolutionUnit() const noexcept { return m_resolutionUnit; }
    // 打印分辨率与它的单位，供摘要换算与下次新建沿用。
    void SetResolution(int resolution, int unit) noexcept;

    // 来源：路径为空表示尚未落到磁盘，格式 id 决定 Ctrl+S 用哪个编码器。
    const std::wstring& Path() const noexcept { return m_path; }
    const std::wstring& FormatId() const noexcept { return m_formatId; }
    void SetSource(std::wstring path, std::wstring formatId);
    void ClearSource() noexcept;

    bool IsDirty() const noexcept { return m_dirty; }
    void SetDirty(bool dirty) noexcept { m_dirty = dirty; }
    void MarkDirty() noexcept { m_dirty = true; }

private:
    int m_width = 0;
    int m_height = 0;
    gfx::Color m_background{ 1.0f, 1.0f, 1.0f, 1.0f };
    std::wstring m_name;
    int m_resolution = 300;
    int m_resolutionUnit = 0;
    std::wstring m_path;
    std::wstring m_formatId;
    bool m_dirty = false;
    LayerList m_layers;
    // 与旧行为一致：新建文档默认选中第 0 层，建层时由宿主确认一次。
    int m_activeLayer = 0;
    uint32_t m_nextLayerNumber = 1;
};

inline Document::Document(int width, int height) noexcept
    : m_width(width)
    , m_height(height)
{
}

inline void Document::SetSize(int width, int height) noexcept
{
    m_width = width;
    m_height = height;
}

inline void Document::SetResolution(int resolution, int unit) noexcept
{
    m_resolution = resolution;
    m_resolutionUnit = unit;
}

inline void Document::SetSource(std::wstring path, std::wstring formatId)
{
    m_path = std::move(path);
    m_formatId = std::move(formatId);
}

// 下限为 1：0 号 id 约定表示"根节点"，不能分配给任何图层。
inline void Document::SetNextLayerNumber(uint32_t value) noexcept
{
    m_nextLayerNumber = value < 1u ? 1u : value;
}

inline void Document::ClearSource() noexcept
{
    m_path.clear();
    m_formatId.clear();
}

} // namespace app
