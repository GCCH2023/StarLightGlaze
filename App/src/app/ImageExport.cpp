#include "app/ImageExport.h"

#include "app/LayerTree.h"
#include "core/FileSystem.h"
#include "core/Log.h"
#include "core/Text.h"
#include "paint/ImageCodec.h"
#include "ui/ComApartment.h"

#include <exception>
#include <filesystem>
#include <new>
#include <utility>

namespace app
{
namespace
{
    class TempImageFile
    {
    public:
        explicit TempImageFile(std::wstring path) : m_path(std::move(path)) {}
        ~TempImageFile()
        {
            if (!m_path.empty() && !m_committed)
            {
                std::error_code error;
                std::filesystem::remove(std::filesystem::path(m_path), error);
            }
        }

        const std::wstring& Path() const noexcept { return m_path; }
        void Commit() noexcept { m_committed = true; }

    private:
        std::wstring m_path;
        bool m_committed = false;
    };

    std::wstring CreateTempImagePath(const std::wstring& target, unsigned long& systemError)
    {
        const std::filesystem::path parent =
            std::filesystem::path(target).parent_path().empty()
                ? std::filesystem::path(L".")
                : std::filesystem::path(target).parent_path();
        return core::CreateUniqueTemporaryFile(parent.wstring(), L"pse", systemError);
    }
} // namespace

bool CaptureImageExport(const Document& document, const std::wstring& path,
                        const paint::ImageCodec& codec, ImageExportSnapshot& snapshot,
                        std::wstring& error)
{
    error.clear();
    snapshot = {};
    if (document.Width() <= 0 || document.Height() <= 0 || document.Layers().empty())
    {
        error = L"画布为空，无法导出";
        return false;
    }

    snapshot.width = document.Width();
    snapshot.height = document.Height();
    snapshot.background = { document.Background().r, document.Background().g,
                            document.Background().b, document.Background().a };
    snapshot.path = path;
    snapshot.codecId = codec.Info().id;

    const std::size_t rowPixels = static_cast<std::size_t>(snapshot.width);
    const std::size_t byteSize = rowPixels * static_cast<std::size_t>(snapshot.height) * 4;
    const LayerList& layers = document.Layers();
    snapshot.layers.reserve(layers.size());
    try
    {
        for (std::size_t index = layers.size(); index-- > 0;)
        {
            const LayerItem& layer = layers[index];
            if (layer.group || layer.pixels == nullptr ||
                !EffectivelyVisible(layers, static_cast<int>(index)))
            {
                continue;
            }
            const paint::BitmapLayer& source = *layer.pixels;
            if (source.Width() != snapshot.width || source.Height() != snapshot.height ||
                source.Pixels() == nullptr)
            {
                continue;
            }
            ImageExportLayer copy;
            copy.pixels.assign(source.Pixels(), source.Pixels() + byteSize);
            copy.blend = layer.blend;
            copy.opacity = layer.opacity;
            // 剪贴蒙版在捕获阶段就烘焙进 alpha：导出快照只带像素与合成参数，
            // 不保存图层 id，交给导出线程再解析关系会缺上下文。
            const int clipBase = app::ResolveClipBase(layers, static_cast<int>(index));
            if (clipBase >= 0)
            {
                const LayerItem& base = layers[static_cast<size_t>(clipBase)];
                if (base.pixels == nullptr || !EffectivelyVisible(layers, clipBase) ||
                    base.pixels->Width() != snapshot.width ||
                    base.pixels->Height() != snapshot.height)
                {
                    // 基底不可见或不可用：这一层整层不导出。
                    continue;
                }
                const float clipOpacity = base.opacity;
                const uint8_t* mask = base.pixels->Pixels();
                uint8_t* target = copy.pixels.data();
                const std::size_t pixels = byteSize / 4;
                for (std::size_t pos = 0; pos < pixels; ++pos)
                {
                    const float alpha =
                        static_cast<float>(target[pos * 4 + 3]) / 255.0f * clipOpacity *
                        (static_cast<float>(mask[pos * 4 + 3]) / 255.0f);
                    target[pos * 4 + 3] = static_cast<uint8_t>(alpha * 255.0f + 0.5f);
                }
            }
            snapshot.layers.push_back(std::move(copy));
        }
    }
    catch (const std::bad_alloc&)
    {
        snapshot = {};
        error = L"导出快照内存不足，请减小画布后重试";
        return false;
    }
    return true;
}

bool WriteImageExport(const ImageExportSnapshot& snapshot,
                      const core::CancellationToken& token, std::wstring& error)
{
    error.clear();
    token.ThrowIfCancellationRequested();
    if (snapshot.width <= 0 || snapshot.height <= 0 || snapshot.path.empty())
    {
        error = L"画布为空，无法导出";
        return false;
    }
    const paint::ImageCodec* codec =
        paint::ImageCodecRegistry::Instance().ById(snapshot.codecId);
    if (codec == nullptr || !codec->Info().canEncode)
    {
        error = L"所选格式暂不支持写入";
        return false;
    }

    const std::size_t rowPixels = static_cast<std::size_t>(snapshot.width);
    const std::size_t byteSize = rowPixels * static_cast<std::size_t>(snapshot.height) * 4;
    try
    {
        paint::ImageData stacked;
        stacked.width = snapshot.width;
        stacked.height = snapshot.height;
        stacked.pixels.assign(byteSize, 0);
        for (const ImageExportLayer& layer : snapshot.layers)
        {
            if (layer.pixels.size() != byteSize)
            {
                error = L"导出图层数据不完整";
                return false;
            }
            for (int y = 0; y < snapshot.height; ++y)
            {
                token.ThrowIfCancellationRequested();
                const std::size_t offset = static_cast<std::size_t>(y) * rowPixels * 4;
                paint::BlendRow(stacked.pixels.data() + offset, layer.pixels.data() + offset,
                                rowPixels, layer.blend, layer.opacity);
            }
        }

        token.ThrowIfCancellationRequested();
        paint::ImageData composed = paint::Composite(stacked, snapshot.background);
        if (composed.Empty())
        {
            error = L"画布为空，无法导出";
            return false;
        }
        if (!codec->Info().supportsAlpha)
        {
            paint::Rgba opaque = snapshot.background;
            if (opaque.a < 1.0f)
            {
                opaque = { 1.0f, 1.0f, 1.0f, 1.0f };
            }
            paint::Flatten(composed, opaque);
        }

        token.ThrowIfCancellationRequested();
        ui::ComApartment apartment(ui::ComApartmentModel::MultiThreaded);
        if (!apartment.IsReady())
        {
            error = L"无法初始化图像编码器";
            return false;
        }

        unsigned long temporaryError = 0;
        TempImageFile temporary(CreateTempImagePath(snapshot.path, temporaryError));
        if (temporary.Path().empty())
        {
            SLG_LOG_ERROR("cannot create export temporary file (error {})", temporaryError);
            error = L"无法创建导出临时文件";
            return false;
        }

        std::string ioError;
        if (!codec->Encode(temporary.Path(), composed, ioError))
        {
            error = core::ToUtf16(ioError.empty() ? "image encode failed" : ioError);
            return false;
        }
        token.ThrowIfCancellationRequested();
        unsigned long replaceError = 0;
        if (!core::ReplaceFileAtomically(temporary.Path(), snapshot.path, replaceError))
        {
            SLG_LOG_ERROR("cannot replace export target (error {})", replaceError);
            error = L"无法写入目标文件";
            return false;
        }
        temporary.Commit();
        SLG_LOG_INFO("image written: {} (codec {})", core::ToUtf8(snapshot.path),
                    core::ToUtf8(codec->Info().id));
        return true;
    }
    catch (const core::TaskCanceled&)
    {
        throw;
    }
    catch (const std::bad_alloc&)
    {
        error = L"导出内存不足，请减小画布后重试";
        return false;
    }
}

} // namespace app
