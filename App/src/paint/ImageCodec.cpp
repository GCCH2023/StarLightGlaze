#include "paint/ImageCodec.h"

#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <new>

namespace paint
{
namespace
{

using Microsoft::WRL::ComPtr;

std::wstring LowerExtension(std::wstring_view path)
{
    const std::size_t dot = path.find_last_of(L'.');
    const std::size_t slash = path.find_last_of(L"\\/");
    if (dot == std::wstring_view::npos ||
        (slash != std::wstring_view::npos && dot < slash))
    {
        return {};
    }
    std::wstring extension(path.substr(dot));
    for (wchar_t& ch : extension)
    {
        if (ch >= L'A' && ch <= L'Z')
        {
            ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
    }
    return extension;
}

std::string Failure(const char* step, HRESULT hr)
{
    return std::format("{} failed (0x{:08X})", step, static_cast<unsigned>(hr));
}

bool MakeFactory(ComPtr<IWICImagingFactory>& factory, std::string& error)
{
    const HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                        CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory),
                                        reinterpret_cast<void**>(factory.GetAddressOf()));
    if (FAILED(hr))
    {
        error = Failure("imaging factory", hr);
        return false;
    }
    return true;
}

// 一种容器格式对应一个对象：容器 GUID 决定编码出口，解码按魔数挑选对象。
// 系统图像组件完成像素格式转换与压缩，本类只负责把结果规整成 ImageData。
class WicCodec final : public ImageCodec
{
public:
    WicCodec(CodecInfo info, const GUID& container)
        : m_info(std::move(info)), m_container(container)
    {
    }

    const CodecInfo& Info() const noexcept override { return m_info; }

    bool Decode(const std::wstring& path, ImageData& out, std::string& error) const override
    {
        if (!m_info.canDecode)
        {
            error = "format is read-only";
            return false;
        }
        ComPtr<IWICImagingFactory> factory;
        if (!MakeFactory(factory, error))
        {
            return false;
        }

        ComPtr<IWICBitmapDecoder> decoder;
        HRESULT hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                                        WICDecodeMetadataCacheOnDemand,
                                                        decoder.GetAddressOf());
        if (FAILED(hr))
        {
            error = Failure("decoder open", hr);
            return false;
        }
        ComPtr<IWICBitmapFrameDecode> frame;
        hr = decoder->GetFrame(0, frame.GetAddressOf());
        if (FAILED(hr))
        {
            error = Failure("decoder frame", hr);
            return false;
        }

        UINT width = 0;
        UINT height = 0;
        hr = frame->GetSize(&width, &height);
        if (FAILED(hr))
        {
            error = Failure("image size", hr);
            return false;
        }
        if (width == 0 || height == 0 || width > 16384 || height > 16384 ||
            static_cast<unsigned long long>(width) * height > 64ULL * 1024 * 1024)
        {
            error = "image size is out of range";
            return false;
        }

        ComPtr<IWICFormatConverter> converter;
        hr = factory->CreateFormatConverter(converter.GetAddressOf());
        if (FAILED(hr))
        {
            error = Failure("format converter", hr);
            return false;
        }
        hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                                   WICBitmapDitherTypeNone, nullptr, 0.0,
                                   WICBitmapPaletteTypeMedianCut);
        if (FAILED(hr))
        {
            error = Failure("pixel conversion", hr);
            return false;
        }

        ImageData decoded;
        decoded.width = static_cast<int>(width);
        decoded.height = static_cast<int>(height);
        try
        {
            decoded.pixels.resize(decoded.ByteSize());
        }
        catch (const std::bad_alloc&)
        {
            error = "image buffer allocation failed";
            return false;
        }
        hr = converter->CopyPixels(nullptr, static_cast<UINT>(decoded.width) * 4,
                                   static_cast<UINT>(decoded.pixels.size()),
                                   decoded.pixels.data());
        if (FAILED(hr))
        {
            error = Failure("pixel copy", hr);
            return false;
        }
        out = std::move(decoded);
        return true;
    }

    bool Encode(const std::wstring& path, const ImageData& image,
                std::string& error) const override
    {
        if (!m_info.canEncode)
        {
            error = "format is read-only";
            return false;
        }
        if (image.Empty() || image.pixels.size() < image.ByteSize())
        {
            error = "image data is incomplete";
            return false;
        }

        ComPtr<IWICImagingFactory> factory;
        if (!MakeFactory(factory, error))
        {
            return false;
        }
        ComPtr<IWICStream> stream;
        HRESULT hr = factory->CreateStream(stream.GetAddressOf());
        if (FAILED(hr))
        {
            error = Failure("stream", hr);
            return false;
        }
        hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
        if (FAILED(hr))
        {
            error = Failure("stream open for write", hr);
            return false;
        }

        ComPtr<IWICBitmapEncoder> encoder;
        hr = factory->CreateEncoder(m_container, nullptr, encoder.GetAddressOf());
        if (FAILED(hr))
        {
            error = Failure("encoder", hr);
            return false;
        }
        hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
        if (FAILED(hr))
        {
            error = Failure("encoder initialize", hr);
            return false;
        }

        ComPtr<IWICBitmapFrameEncode> frame;
        ComPtr<IPropertyBag2> options;
        hr = encoder->CreateNewFrame(frame.GetAddressOf(), options.GetAddressOf());
        if (FAILED(hr))
        {
            error = Failure("encoder frame", hr);
            return false;
        }
        hr = frame->Initialize(options.Get());
        if (FAILED(hr))
        {
            error = Failure("frame initialize", hr);
            return false;
        }
        hr = frame->SetSize(static_cast<UINT>(image.width), static_cast<UINT>(image.height));
        if (FAILED(hr))
        {
            error = Failure("frame size", hr);
            return false;
        }

        // 编码器可能拒绝 RGBA 并给出它能接受的实际格式，按返回值重排缓冲区。
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppRGBA;
        hr = frame->SetPixelFormat(&format);
        if (FAILED(hr))
        {
            error = Failure("frame pixel format", hr);
            return false;
        }

        const int width = image.width;
        const int height = image.height;
        const auto at = [&image, width](int x, int y, int channel) -> uint8_t
        {
            return image.pixels[(static_cast<std::size_t>(y) * width + x) * 4 + channel];
        };
        std::vector<uint8_t> buffer;
        UINT stride = 0;
        try
        {
            if (IsEqualGUID(format, GUID_WICPixelFormat32bppRGBA))
            {
                buffer.assign(image.pixels.begin(), image.pixels.begin() +
                                                        static_cast<std::ptrdiff_t>(image.ByteSize()));
                stride = static_cast<UINT>(width) * 4;
            }
            else if (IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA))
            {
                buffer.resize(image.ByteSize());
                for (int y = 0; y < height; ++y)
                {
                    for (int x = 0; x < width; ++x)
                    {
                        const std::size_t offset = (static_cast<std::size_t>(y) * width + x) * 4;
                        buffer[offset + 0] = at(x, y, 2);
                        buffer[offset + 1] = at(x, y, 1);
                        buffer[offset + 2] = at(x, y, 0);
                        buffer[offset + 3] = at(x, y, 3);
                    }
                }
                stride = static_cast<UINT>(width) * 4;
            }
            else if (IsEqualGUID(format, GUID_WICPixelFormat24bppBGR))
            {
                stride = static_cast<UINT>(((width * 3 + 3) / 4) * 4);
                buffer.assign(static_cast<std::size_t>(stride) * height, 0);
                for (int y = 0; y < height; ++y)
                {
                    for (int x = 0; x < width; ++x)
                    {
                        const std::size_t offset = static_cast<std::size_t>(y) * stride + x * 3;
                        buffer[offset + 0] = at(x, y, 2);
                        buffer[offset + 1] = at(x, y, 1);
                        buffer[offset + 2] = at(x, y, 0);
                    }
                }
            }
            else
            {
                error = "encoder requested an unsupported pixel layout";
                return false;
            }
        }
        catch (const std::bad_alloc&)
        {
            error = "encoder buffer allocation failed";
            return false;
        }

        hr = frame->WritePixels(static_cast<UINT>(height), stride,
                                static_cast<UINT>(buffer.size()), buffer.data());
        if (FAILED(hr))
        {
            error = Failure("frame pixel write", hr);
            return false;
        }
        hr = frame->Commit();
        if (FAILED(hr))
        {
            error = Failure("frame commit", hr);
            return false;
        }
        hr = encoder->Commit();
        if (FAILED(hr))
        {
            error = Failure("encoder commit", hr);
            return false;
        }
        return true;
    }

private:
    CodecInfo m_info;
    const GUID& m_container;
};

CodecInfo MakeInfo(std::wstring id, std::wstring name,
                   std::vector<std::wstring> extensions,
                   std::vector<std::vector<uint8_t>> signatures, bool canEncode,
                   bool supportsAlpha)
{
    CodecInfo info;
    info.id = std::move(id);
    info.name = std::move(name);
    info.extensions = std::move(extensions);
    info.signatures = std::move(signatures);
    info.canEncode = canEncode;
    info.supportsAlpha = supportsAlpha;
    return info;
}

} // namespace

bool ImageCodec::MatchesSignature(const uint8_t* header, std::size_t size) const
{
    if (header == nullptr)
    {
        return false;
    }
    for (const auto& signature : Info().signatures)
    {
        if (!signature.empty() && size >= signature.size() &&
            std::equal(signature.begin(), signature.end(), header))
        {
            return true;
        }
    }
    return false;
}

bool ImageCodec::MatchesPath(std::wstring_view path) const
{
    const std::wstring extension = LowerExtension(path);
    if (extension.empty())
    {
        return false;
    }
    for (const auto& candidate : Info().extensions)
    {
        if (extension == candidate)
        {
            return true;
        }
    }
    return false;
}

bool ImageCodec::Matches(const uint8_t* header, std::size_t size,
                         std::wstring_view path) const
{
    return MatchesSignature(header, size) || MatchesPath(path);
}

ImageCodecRegistry& ImageCodecRegistry::Instance()
{
    static ImageCodecRegistry registry;
    return registry;
}

void ImageCodecRegistry::Register(std::unique_ptr<ImageCodec> codec)
{
    if (!codec || codec->Info().id.empty() || ById(codec->Info().id) != nullptr)
    {
        return;
    }
    m_codecs.push_back(std::move(codec));
}

const ImageCodec* ImageCodecRegistry::ById(std::wstring_view id) const
{
    for (const auto& codec : m_codecs)
    {
        if (std::wstring_view(codec->Info().id) == id)
        {
            return codec.get();
        }
    }
    return nullptr;
}

const ImageCodec* ImageCodecRegistry::ByHeader(const uint8_t* header, std::size_t size,
                                               std::wstring_view path) const
{
    for (const auto& codec : m_codecs)
    {
        if (codec->Info().canDecode && codec->MatchesSignature(header, size))
        {
            return codec.get();
        }
    }
    for (const auto& codec : m_codecs)
    {
        if (codec->Info().canDecode && codec->MatchesPath(path))
        {
            return codec.get();
        }
    }
    return nullptr;
}

const ImageCodec* ImageCodecRegistry::ByPath(std::wstring_view path) const
{
    for (const auto& codec : m_codecs)
    {
        if (codec->Info().canDecode && codec->MatchesPath(path))
        {
            return codec.get();
        }
    }
    return nullptr;
}

const ImageCodec* ImageCodecRegistry::EncoderFor(std::wstring_view path) const
{
    const std::wstring extension = LowerExtension(path);
    if (extension.empty())
    {
        return nullptr;
    }
    for (const auto& codec : m_codecs)
    {
        if (!codec->Info().canEncode)
        {
            continue;
        }
        for (const auto& candidate : codec->Info().extensions)
        {
            if (extension == candidate)
            {
                return codec.get();
            }
        }
    }
    return nullptr;
}

std::vector<FileFilter> ImageCodecRegistry::OpenFilters() const
{
    std::vector<FileFilter> filters;
    std::wstring combined;
    for (const auto& codec : m_codecs)
    {
        if (!codec->Info().canDecode)
        {
            continue;
        }
        std::wstring pattern;
        for (const auto& extension : codec->Info().extensions)
        {
            if (!combined.empty())
            {
                combined += L';';
            }
            combined += L'*' + extension;
            if (!pattern.empty())
            {
                pattern += L';';
            }
            pattern += L'*' + extension;
        }
        filters.push_back({ codec->Info().name, pattern });
    }
    if (!combined.empty())
    {
        filters.insert(filters.begin(), { L"所有支持的图像", combined });
    }
    return filters;
}

std::vector<FileFilter> ImageCodecRegistry::SaveFilters() const
{
    std::vector<FileFilter> filters;
    for (const auto& codec : m_codecs)
    {
        if (!codec->Info().canEncode)
        {
            continue;
        }
        std::wstring pattern;
        for (const auto& extension : codec->Info().extensions)
        {
            if (!pattern.empty())
            {
                pattern += L';';
            }
            pattern += L'*' + extension;
        }
        filters.push_back({ codec->Info().name, pattern });
    }
    return filters;
}

void RegisterBuiltinImageCodecs()
{
    auto& registry = ImageCodecRegistry::Instance();
    const auto add = [&registry](CodecInfo info, const GUID& container)
    {
        if (registry.ById(info.id) == nullptr)
        {
            registry.Register(std::make_unique<WicCodec>(std::move(info), container));
        }
    };

    add(MakeInfo(L"png", L"PNG 图像", { L".png" },
                 { { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A } }, true, true),
        GUID_ContainerFormatPng);
    add(MakeInfo(L"jpeg", L"JPEG 图像", { L".jpg", L".jpeg" },
                 { { 0xFF, 0xD8, 0xFF } }, true, false),
        GUID_ContainerFormatJpeg);
    add(MakeInfo(L"bmp", L"BMP 图像", { L".bmp" },
                 { { 0x42, 0x4D } }, true, false),
        GUID_ContainerFormatBmp);
    // 调色板量化需要单独策略，先只开放读取；注册项本身就是后续扩展的落点。
    add(MakeInfo(L"gif", L"GIF 图像", { L".gif" },
                 { { 0x47, 0x49, 0x46 } }, false, false),
        GUID_ContainerFormatGif);
}

std::vector<uint8_t> ReadFileHeader(const std::wstring& path, std::size_t bytes,
                                    std::string& error)
{
    error.clear();
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    if (!file)
    {
        error = "cannot open image file";
        return {};
    }
    std::vector<uint8_t> header(bytes);
    file.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(bytes));
    header.resize(static_cast<std::size_t>(file.gcount()));
    if (header.empty())
    {
        error = "image file is empty";
    }
    return header;
}

ImageData Composite(const ImageData& layer, const Rgba& background)
{
    ImageData result;
    if (layer.Empty() || layer.pixels.size() < layer.ByteSize())
    {
        return result;
    }
    result.width = layer.width;
    result.height = layer.height;
    result.pixels.resize(layer.ByteSize());

    const float ba = std::clamp(background.a, 0.0f, 1.0f);
    const auto channel = [](float value) -> uint8_t
    {
        return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    for (std::size_t index = 0; index < result.pixels.size(); index += 4)
    {
        const float la = static_cast<float>(layer.pixels[index + 3]) / 255.0f;
        const float outA = la + ba * (1.0f - la);
        const float k = ba * (1.0f - la);
        const float r = layer.pixels[index + 0] / 255.0f * la + background.r * k;
        const float g = layer.pixels[index + 1] / 255.0f * la + background.g * k;
        const float b = layer.pixels[index + 2] / 255.0f * la + background.b * k;
        if (outA > 0.0f)
        {
            result.pixels[index + 0] = channel(r / outA);
            result.pixels[index + 1] = channel(g / outA);
            result.pixels[index + 2] = channel(b / outA);
            result.pixels[index + 3] = channel(outA);
        }
        // outA 为 0 时四个通道保持 0：无颜色可保留。
    }
    return result;
}

void Flatten(ImageData& image, const Rgba& opaque)
{
    if (image.pixels.empty())
    {
        return;
    }
    const auto channel = [](float value) -> uint8_t
    {
        return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    for (std::size_t index = 0; index + 3 < image.pixels.size(); index += 4)
    {
        const float a = static_cast<float>(image.pixels[index + 3]) / 255.0f;
        const float inverse = 1.0f - a;
        image.pixels[index + 0] = channel(image.pixels[index + 0] / 255.0f * a +
                                          opaque.r * inverse);
        image.pixels[index + 1] = channel(image.pixels[index + 1] / 255.0f * a +
                                          opaque.g * inverse);
        image.pixels[index + 2] = channel(image.pixels[index + 2] / 255.0f * a +
                                          opaque.b * inverse);
        image.pixels[index + 3] = 255;
    }
}

} // namespace paint
