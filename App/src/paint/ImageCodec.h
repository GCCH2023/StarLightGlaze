#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace paint
{

// 编解码层只认一份扁平像素：RGBA8、直通 alpha、行优先、每行 width*4 字节、无行填充。
// 图层模型、背景策略与文件对话框都不属于这一层，因此新的文件格式不必改动窗口代码。
struct ImageData
{
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;

    bool Empty() const noexcept { return width <= 0 || height <= 0 || pixels.empty(); }
    std::size_t ByteSize() const noexcept
    {
        return static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
    }
};

// 与渲染层的颜色结构解耦：编解码层不依赖 GPU 类型，独立复用与测试。
struct Rgba
{
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

// 文件对话框的过滤器项。注册表按能力生成，新增格式会自动出现在界面里。
struct FileFilter
{
    std::wstring label;
    std::wstring pattern;
};

struct CodecInfo
{
    // 稳定标识，写进文档状态；不随界面文案变化。
    std::wstring id;
    std::wstring name;
    // 含点的小写扩展名，例如 L".jpg"、L".jpeg"。
    std::vector<std::wstring> extensions;
    // 文件头签名。识别以签名为准，扩展名只在签名都不匹配时兜底。
    std::vector<std::vector<uint8_t>> signatures;
    bool canDecode = true;
    bool canEncode = false;
    // 编码器能否保留 alpha；不能时由调用方先压成不透明图像。
    bool supportsAlpha = false;
};

// 一种图像格式的完整契约。新增格式 = 新写一个子类并注册，不改注册表与窗口。
class ImageCodec
{
public:
    virtual ~ImageCodec() = default;

    virtual const CodecInfo& Info() const noexcept = 0;
    virtual bool Decode(const std::wstring& path, ImageData& out, std::string& error) const = 0;
    virtual bool Encode(const std::wstring& path, const ImageData& image,
                        std::string& error) const = 0;

    bool MatchesSignature(const uint8_t* header, std::size_t size) const;
    bool MatchesPath(std::wstring_view path) const;
    bool Matches(const uint8_t* header, std::size_t size, std::wstring_view path) const;
};

class ImageCodecRegistry
{
public:
    static ImageCodecRegistry& Instance();

    // 同一 id 只注册一次：初始化与自检可能各自调用一次注册函数。
    void Register(std::unique_ptr<ImageCodec> codec);
    const std::vector<std::unique_ptr<ImageCodec>>& Codecs() const noexcept { return m_codecs; }

    const ImageCodec* ById(std::wstring_view id) const;
    // 先全表比签名，再全表按扩展名兜底，避免签名缺失的格式被扩展名抢先。
    const ImageCodec* ByHeader(const uint8_t* header, std::size_t size,
                               std::wstring_view path) const;
    const ImageCodec* ByPath(std::wstring_view path) const;
    const ImageCodec* EncoderFor(std::wstring_view path) const;

    // 首项是「所有支持的图像」，其后每种解码格式一项。
    std::vector<FileFilter> OpenFilters() const;
    // 只列可写格式，顺序即文件对话框的过滤器索引顺序。
    std::vector<FileFilter> SaveFilters() const;

private:
    std::vector<std::unique_ptr<ImageCodec>> m_codecs;
};

// 内置格式集中登记在这里。以后加格式只需在本函数里多注册一项。
void RegisterBuiltinImageCodecs();

// 读文件头用于格式探测；失败时 error 给出原因，返回空向量。
std::vector<uint8_t> ReadFileHeader(const std::wstring& path, std::size_t bytes,
                                    std::string& error);

// 图层 over 背景的标准 source-over 合成，结果仍是直通 alpha。
ImageData Composite(const ImageData& layer, const Rgba& background);
// 目标格式不带 alpha 时压到指定的不透明底色。
void Flatten(ImageData& image, const Rgba& opaque);

} // namespace paint
