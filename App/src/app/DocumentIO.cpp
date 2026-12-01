#include "app/DocumentIO.h"

#include "app/AppMetrics.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/FileSystem.h"
#include "core/Log.h"
#include "core/Process.h"
#include "core/Text.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <unordered_set>

namespace app
{
namespace
{
    // 最近文件单独存一份 ini，避免与布局/键位配置互相覆盖。
    std::wstring RecentFilePath()
    {
        return core::LocalDataDirectory() + L"\\recent.ini";
    }

    std::wstring RecoveryDirectoryPath()
    {
        return core::LocalDataDirectory() + L"\\recovery";
    }

    std::wstring RecoveryManifestPath()
    {
        return RecoveryDirectoryPath() + L"\\manifest.txt";
    }

    std::wstring RecoveryDocumentPath(uint64_t bundle, uint64_t generation)
    {
        return RecoveryDirectoryPath() +
               std::format(L"\\doc-{}-{}.slg", bundle, generation);
    }

    uint64_t NextRecoveryBundle()
    {
        static std::atomic<uint64_t> sequence{ 0 };
        const uint64_t ticks = core::SystemTimeTicks();
        const uint64_t process = core::CurrentProcessId();
        uint64_t bundle = 0;
        do
        {
            bundle = ticks ^ (process << 32) ^
                     sequence.fetch_add(1, std::memory_order_relaxed);
        } while (bundle == 0);
        return bundle;
    }

    bool WriteRecoveryManifest(uint64_t bundle, const std::vector<uint64_t>& generations,
                               std::wstring& error)
    {
        const std::wstring path = RecoveryManifestPath();
        const std::wstring temporary = path + L".tmp";
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        stream << "PSRECOV2\n" << bundle << '\n' << generations.size() << '\n';
        for (const uint64_t generation : generations)
        {
            stream << generation << '\n';
        }
        stream.flush();
        if (!stream.good())
        {
            stream.close();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            error = L"恢复清单写入失败";
            return false;
        }
        stream.close();
        if (!stream)
        {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            error = L"恢复清单写入失败";
            return false;
        }
        unsigned long code = 0;
        if (!core::ReplaceFileAtomically(temporary, path, code))
        {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            error = std::format(L"恢复清单提交失败（错误 {}）", code);
            return false;
        }
        return true;
    }

    bool ReadRecoveryManifest(uint64_t& bundle, std::vector<uint64_t>& generations,
                              std::wstring& error)
    {
        bundle = 0;
        generations.clear();
        std::ifstream stream(RecoveryManifestPath(), std::ios::binary);
        std::string magic;
        uint64_t count = 0;
        if (!(stream >> magic >> bundle >> count) || magic != "PSRECOV2" || bundle == 0 ||
            count == 0 || count > kMaxRecoveryDocuments)
        {
            error = L"恢复清单无效";
            return false;
        }

        std::unordered_set<uint64_t> unique;
        generations.reserve(static_cast<size_t>(count));
        for (uint64_t index = 0; index < count; ++index)
        {
            uint64_t generation = 0;
            if (!(stream >> generation) || generation == 0 || !unique.insert(generation).second)
            {
                error = L"恢复清单中的文档编号无效";
                return false;
            }
            generations.push_back(generation);
        }
        std::string trailing;
        if (stream >> trailing)
        {
            error = L"恢复清单包含多余数据";
            return false;
        }
        return true;
    }

    void PruneRecoveryDocuments(uint64_t bundle, const std::unordered_set<uint64_t>& generations)
    {
        std::unordered_set<std::wstring> keep;
        keep.reserve(generations.size());
        for (const uint64_t generation : generations)
        {
            keep.insert(std::format(L"doc-{}-{}.slg", bundle, generation));
        }

        std::error_code ignored;
        for (const auto& entry : std::filesystem::directory_iterator(RecoveryDirectoryPath(), ignored))
        {
            if (!entry.is_regular_file(ignored))
            {
                continue;
            }
            const std::wstring name = entry.path().filename().wstring();
            const bool generated = name.starts_with(L"doc-") &&
                                   (name.ends_with(L".slg") || name.ends_with(L".tmp"));
            if (generated && !keep.contains(name))
            {
                std::filesystem::remove(entry.path(), ignored);
            }
        }
    }
} // namespace

DocumentFileData DocumentIO::Capture(const Document& document)
{
    DocumentFileData data;
    data.name = document.Name();
    data.width = document.Width();
    data.height = document.Height();
    data.resolution = document.Resolution();
    data.resolutionUnit = document.ResolutionUnit();
    data.background = document.Background();
    data.layers = document.Layers();
    data.activeLayer = document.ActiveLayer();
    data.nextLayerNumber = document.NextLayerNumber();
    return data;
}

bool DocumentIO::SaveNative(const std::wstring& path, const DocumentFileData& data,
                            std::wstring& error)
{
    error.clear();
    return SaveDocumentToFile(path, data, error);
}

bool DocumentIO::LoadNative(const std::wstring& path, DocumentFileData& data,
                            std::wstring& error)
{
    error.clear();
    return LoadDocumentFromFile(path, data, error);
}

bool DocumentIO::IsNativePath(const std::wstring& path)
{
    // 扩展名可能是用户改过的，文件头才是最终依据。
    return IsDocumentFilePath(path) || HasDocumentFileHeader(path);
}

bool DocumentIO::DecodeImage(const std::wstring& path, paint::ImageData& image,
                             const paint::ImageCodec*& codec, std::wstring& error)
{
    error.clear();
    codec = nullptr;
    const auto& registry = paint::ImageCodecRegistry::Instance();
    std::string ioError;
    const std::vector<uint8_t> header = paint::ReadFileHeader(path, 16, ioError);
    if (header.empty())
    {
        error = core::ToUtf16(ioError.empty() ? "cannot read image file" : ioError);
        return false;
    }

    const paint::ImageCodec* decodedBy = registry.ByHeader(header.data(), header.size(), path);
    if (decodedBy == nullptr)
    {
        error = L"不支持的图像格式";
        return false;
    }
    paint::ImageData decoded;
    if (!decodedBy->Decode(path, decoded, ioError))
    {
        error = core::ToUtf16(ioError.empty() ? "image decode failed" : ioError);
        return false;
    }
    if (decoded.Empty() || decoded.pixels.size() < decoded.ByteSize())
    {
        error = L"图像数据不完整";
        return false;
    }

    image = std::move(decoded);
    codec = decodedBy;
    return true;
}

std::wstring DocumentIO::RecoveryPath()
{
    return RecoveryManifestPath();
}

bool DocumentIO::HasRecovery()
{
    std::error_code error;
    return std::filesystem::exists(std::filesystem::path(RecoveryManifestPath()), error) ||
           std::filesystem::exists(std::filesystem::path(DocumentRecoveryFilePath()), error);
}

bool DocumentIO::LoadRecovery(std::vector<DocumentFileData>& documents, std::wstring& error)
{
    documents.clear();
    error.clear();
    std::error_code fileError;
    if (std::filesystem::exists(std::filesystem::path(RecoveryManifestPath()), fileError))
    {
        uint64_t bundle = 0;
        std::vector<uint64_t> generations;
        if (!ReadRecoveryManifest(bundle, generations, error))
        {
            return false;
        }
        documents.reserve(generations.size());
        for (const uint64_t generation : generations)
        {
            DocumentFileData data;
            if (!LoadNative(RecoveryDocumentPath(bundle, generation), data, error))
            {
                documents.clear();
                return false;
            }
            documents.push_back(std::move(data));
        }
        return true;
    }

    DocumentFileData legacy;
    if (!LoadNative(DocumentRecoveryFilePath(), legacy, error))
    {
        documents.clear();
        return false;
    }
    documents.push_back(std::move(legacy));
    return true;
}

bool DocumentIO::SaveRecovery(const std::vector<RecoveryDocument>& documents, std::wstring& error)
{
    error.clear();
    if (documents.empty())
    {
        DiscardRecovery();
        return true;
    }
    if (documents.size() > kMaxRecoveryDocuments)
    {
        error = L"恢复文档数量超出上限";
        return false;
    }

    std::unordered_set<uint64_t> generations;
    generations.reserve(documents.size());
    for (const RecoveryDocument& document : documents)
    {
        if (document.generation == 0 || !generations.insert(document.generation).second)
        {
            error = L"恢复文档编号无效";
            return false;
        }
    }

    std::error_code directoryError;
    std::filesystem::create_directories(RecoveryDirectoryPath(), directoryError);
    if (directoryError)
    {
        error = std::format(L"无法创建恢复目录（错误 {}）", directoryError.value());
        return false;
    }

    const uint64_t bundle = NextRecoveryBundle();
    std::vector<uint64_t> orderedGenerations;
    orderedGenerations.reserve(documents.size());
    for (const RecoveryDocument& document : documents)
    {
        if (!SaveNative(RecoveryDocumentPath(bundle, document.generation), document.data, error))
        {
            return false;
        }
        orderedGenerations.push_back(document.generation);
    }
    if (!WriteRecoveryManifest(bundle, orderedGenerations, error))
    {
        return false;
    }

    PruneRecoveryDocuments(bundle, generations);
    std::filesystem::remove(std::filesystem::path(DocumentRecoveryFilePath()), directoryError);
    return true;
}

void DocumentIO::DiscardRecovery()
{
    std::error_code ignored;
    std::filesystem::remove(std::filesystem::path(RecoveryManifestPath()), ignored);
    std::filesystem::remove(std::filesystem::path(RecoveryManifestPath() + L".tmp"), ignored);
    PruneRecoveryDocuments(0, {});
    std::filesystem::remove(std::filesystem::path(DocumentRecoveryFilePath()), ignored);
    std::filesystem::remove(std::filesystem::path(RecoveryDirectoryPath()), ignored);
}

void DocumentIO::LoadRecent()
{
    core::Config config;
    const std::wstring path = RecentFilePath();
    config.Load(path);
    const int count = std::clamp(config.GetInt(L"recent.count", 0), 0, kMaxRecentFiles);
    m_recentFiles.clear();
    for (int i = 0; i < count; ++i)
    {
        const std::wstring entry = config.Get(std::format(L"recent.{}", i), L"");
        if (entry.empty() ||
            std::find(m_recentFiles.begin(), m_recentFiles.end(), entry) != m_recentFiles.end())
        {
            continue;
        }
        m_recentFiles.push_back(entry);
    }
    SLG_LOG_INFO("recent files loaded: {}", m_recentFiles.size());
}

void DocumentIO::SaveRecent() const
{
    core::Config config;
    const std::wstring path = RecentFilePath();
    config.Load(path);
    for (int i = 0; i < kMaxRecentFiles; ++i)
    {
        config.Set(std::format(L"recent.{}", i), L"");
    }
    config.SetInt(L"recent.count", static_cast<int>(m_recentFiles.size()));
    for (std::size_t i = 0; i < m_recentFiles.size(); ++i)
    {
        config.Set(std::format(L"recent.{}", i), m_recentFiles[i]);
    }
    if (!config.Save())
    {
        SLG_LOG_WARN("recent files save failed: {}", core::ToUtf8(path));
    }
}

void DocumentIO::RecordRecent(std::wstring_view path)
{
    if (path.empty())
    {
        return;
    }
    const std::wstring full(path);
    m_recentFiles.erase(std::remove(m_recentFiles.begin(), m_recentFiles.end(), full),
                        m_recentFiles.end());
    m_recentFiles.insert(m_recentFiles.begin(), full);
    if (m_recentFiles.size() > static_cast<std::size_t>(kMaxRecentFiles))
    {
        m_recentFiles.resize(static_cast<std::size_t>(kMaxRecentFiles));
    }
}

void DocumentIO::RemoveRecent(std::wstring_view path)
{
    const std::wstring full(path);
    const auto newEnd = std::remove(m_recentFiles.begin(), m_recentFiles.end(), full);
    if (newEnd == m_recentFiles.end())
    {
        return;
    }
    m_recentFiles.erase(newEnd, m_recentFiles.end());
}

// ---- 像素换出缓存 ----
// 只换出"整层像素"，形状/文字参数留在内存里：这些是生成缓存的依据，体积也小。
// 文件是裸 RGBA8，不做压缩——换出是为了腾内存，压缩反而要额外缓冲与 CPU。

namespace
{
    std::wstring PixelCacheDirectoryPath()
    {
        return core::LocalDataDirectory() + L"\\pixel-cache";
    }

    struct PixelCacheHeader
    {
        char magic[8] = { 'S', 'L', 'G', 'C', 'A', 'C', 'H', 'E' };
        uint64_t generation = 0;
        uint32_t layerCount = 0;
    };

    struct PixelCacheEntry
    {
        uint32_t id = 0;
        int32_t width = 0;
        int32_t height = 0;
        int32_t pitch = 0;
        uint64_t bytes = 0;
    };
} // namespace

std::wstring DocumentIO::PixelCachePath(uint64_t generation)
{
    return PixelCacheDirectoryPath() + std::format(L"\\doc-{}.pixels", generation);
}

bool DocumentIO::SavePixelCache(const std::wstring& path, const Document& document,
                                std::wstring& error)
{
    std::error_code code;
    std::filesystem::create_directories(PixelCacheDirectoryPath(), code);

    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream)
    {
        error = L"像素缓存写入失败";
        return false;
    }

    uint32_t layerCount = 0;
    for (const LayerItem& layer : document.Layers())
    {
        if (layer.pixels != nullptr)
        {
            ++layerCount;
        }
    }
    PixelCacheHeader header;
    header.generation = 0;
    header.layerCount = layerCount;
    stream.write(reinterpret_cast<const char*>(&header), sizeof(header));
    for (const LayerItem& layer : document.Layers())
    {
        if (layer.pixels == nullptr)
        {
            continue;
        }
        const paint::BitmapLayer& pixels = *layer.pixels;
        PixelCacheEntry entry;
        entry.id = layer.id;
        entry.width = pixels.Width();
        entry.height = pixels.Height();
        entry.pitch = pixels.RowPitch();
        entry.bytes = static_cast<uint64_t>(entry.pitch) * static_cast<uint64_t>(entry.height);
        stream.write(reinterpret_cast<const char*>(&entry), sizeof(entry));
        stream.write(reinterpret_cast<const char*>(pixels.Pixels()),
                     static_cast<std::streamsize>(entry.bytes));
    }
    stream.flush();
    if (!stream.good())
    {
        stream.close();
        std::filesystem::remove(path, code);
        error = L"像素缓存写入失败";
        return false;
    }
    stream.close();
    if (!stream)
    {
        std::filesystem::remove(path, code);
        error = L"像素缓存写入失败";
        return false;
    }
    return true;
}

bool DocumentIO::LoadPixelCache(const std::wstring& path, Document& document,
                                std::wstring& error)
{
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
    {
        error = L"像素缓存缺失";
        return false;
    }
    PixelCacheHeader header;
    stream.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!stream || std::memcmp(header.magic, "SLGCACHE", 8) != 0 ||
        header.layerCount > static_cast<uint32_t>(kMaxLayerCount))
    {
        error = L"像素缓存损坏";
        return false;
    }

    struct RestoredLayer
    {
        LayerItem* layer;
        std::shared_ptr<paint::BitmapLayer> pixels;
    };
    std::vector<RestoredLayer> restored;
    restored.reserve(header.layerCount);
    std::unordered_set<uint32_t> unique;
    unique.reserve(header.layerCount);
    for (uint32_t index = 0; index < header.layerCount; ++index)
    {
        PixelCacheEntry entry;
        stream.read(reinterpret_cast<char*>(&entry), sizeof(entry));
        const uint64_t rowBytes = static_cast<uint64_t>(entry.width) * 4u;
        const uint64_t expectedBytes = rowBytes * static_cast<uint64_t>(entry.height);
        if (!stream || entry.width <= 0 || entry.height <= 0 || entry.pitch <= 0 ||
            static_cast<uint64_t>(entry.pitch) != rowBytes || entry.bytes != expectedBytes ||
            expectedBytes > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max()) ||
            entry.width != document.Width() || entry.height != document.Height() ||
            !unique.insert(entry.id).second)
        {
            error = L"像素缓存损坏";
            return false;
        }
        LayerItem* target = nullptr;
        for (LayerItem& layer : document.Layers())
        {
            if (layer.id == entry.id)
            {
                target = &layer;
                break;
            }
        }
        if (target == nullptr)
        {
            // 图层在换出后被删掉了：跳过这块数据，但要按字节长度读过去。
            stream.seekg(static_cast<std::streamoff>(entry.bytes), std::ios::cur);
            if (!stream)
            {
                error = L"像素缓存损坏";
                return false;
            }
            continue;
        }
        auto pixels = std::make_shared<paint::BitmapLayer>();
        if (!pixels->Reset(entry.width, entry.height))
        {
            error = L"像素缓存读回时分配失败";
            return false;
        }
        stream.read(reinterpret_cast<char*>(pixels->WritablePixels()),
                    static_cast<std::streamsize>(entry.bytes));
        if (!stream)
        {
            error = L"像素缓存损坏";
            return false;
        }
        restored.push_back({ target, std::move(pixels) });
    }
    if (stream.peek() != std::char_traits<char>::eof() || stream.bad())
    {
        error = L"像素缓存损坏";
        return false;
    }
    for (RestoredLayer& layer : restored)
    {
        layer.layer->pixels = std::move(layer.pixels);
    }
    return true;
}

void DocumentIO::DeletePixelCache(const std::wstring& path)
{
    if (path.empty())
    {
        return;
    }
    std::error_code code;
    std::filesystem::remove(path, code);
}

void DocumentIO::PurgePixelCache()
{
    std::error_code code;
    std::filesystem::remove_all(PixelCacheDirectoryPath(), code);
}

} // namespace app
