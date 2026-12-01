#include "app/DocumentLifecycle.h"

#include "app/AppMetrics.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <utility>

namespace app
{

uint32_t ResetDefaultLayers(Document& document, int layerCount)
{
    Document::LayerList& layers = document.Layers();
    layers.clear();
    layers.reserve(kMaxLayerCount);
    layerCount = std::clamp(layerCount, 1, kMaxLayerCount);
    for (uint32_t number = 1; number <= static_cast<uint32_t>(layerCount); ++number)
    {
        layers.push_back({ number, std::format(L"图层 {}", number) });
    }
    document.SetActiveLayer(0);
    const uint32_t next = static_cast<uint32_t>(layerCount) + 1;
    document.SetNextLayerNumber(next);
    return next;
}

int AdoptDocumentLayers(Document& document, DocumentFileData&& data,
                        const std::wstring& path, bool dirty)
{
    document.Layers() = std::move(data.layers);
    const int count = static_cast<int>(document.Layers().size());
    const int active = std::clamp(data.activeLayer, 0, count > 0 ? count - 1 : 0);
    document.SetActiveLayer(active);
    document.SetNextLayerNumber(data.nextLayerNumber);
    // 来源与脏标记随打开的文件一起落位：保存路径由此决定后续 Ctrl+S 走向。
    BindDocumentSource(document, path,
                       path.empty() ? std::wstring{} : std::wstring(kDocumentFormatId), dirty);
    return active;
}

void BindDocumentSource(Document& document, const std::wstring& path,
                        std::wstring formatId, bool dirty, bool nameFromPath)
{
    document.SetSource(path, std::move(formatId));
    if (nameFromPath)
    {
        document.SetName(std::filesystem::path(path).stem().wstring());
    }
    document.SetDirty(dirty);
}

void InitializeDocumentMetadata(Document& document, const gfx::Color& background,
                                std::wstring name, int resolution, int resolutionUnit)
{
    document.SetBackground(background);
    document.SetName(name.empty() ? std::wstring(kUntitledDocumentName) : std::move(name));
    document.SetResolution(resolution, resolutionUnit);
    // 新文档没有来源文件；打开流程会在本函数返回后补上路径与格式。
    document.ClearSource();
    document.SetDirty(false);
}

std::size_t DocumentPixelBytes(const Document& document)
{
    std::size_t bytes = 0;
    for (const LayerItem& layer : document.Layers())
    {
        if (layer.pixels != nullptr)
        {
            bytes += static_cast<std::size_t>(layer.pixels->RowPitch()) *
                     static_cast<std::size_t>(layer.pixels->Height());
        }
    }
    return bytes;
}

std::size_t DocumentFilePixelBytes(const DocumentFileData& data)
{
    std::size_t bytes = 0;
    for (const LayerItem& layer : data.layers)
    {
        if (layer.pixels != nullptr)
        {
            bytes += static_cast<std::size_t>(layer.pixels->RowPitch()) *
                     static_cast<std::size_t>(layer.pixels->Height());
        }
    }
    return bytes;
}

} // namespace app
