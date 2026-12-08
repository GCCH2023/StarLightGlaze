#include "app/DocumentFile.h"

#include "app/AppMetrics.h"

#include "core/Config.h"
#include "core/FileSystem.h"
#include "core/Text.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <memory>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace app
{
namespace
{

// ---- 文件布局 ----
//
//   0..95   固定头部（magic/版本/尺寸/各段长度/校验和）
//   96..    文档名 UTF-8（nameBytes）
//           图层元数据（metadataBytes）：每层定长记录 + 名称 + 文字参数
//           像素段（pixelBytes）：按图层顺序，每层 width*height*4 字节
//
// 校验和覆盖头部之后的全部字节；头部里的长度字段先算好，最后回填。
constexpr std::size_t kHeaderBytes = 96;
constexpr std::size_t kLayerRecordBytes = 32;
constexpr std::size_t kTextRecordBytes = 36;

constexpr uint32_t kLayerFlagGroup = 1u << 0;
constexpr uint32_t kLayerFlagVisible = 1u << 1;
constexpr uint32_t kLayerFlagLocked = 1u << 2;
constexpr uint32_t kLayerFlagExpanded = 1u << 3;
constexpr uint32_t kLayerFlagHasPixels = 1u << 4;
constexpr uint32_t kLayerFlagHasText = 1u << 5;
// 版本 2 起：图层类型为矢量层，以及记录尾部携带形状块。
constexpr uint32_t kLayerFlagVector = 1u << 6;
constexpr uint32_t kLayerFlagHasShapes = 1u << 7;
// 版本 8 起：本层是剪贴蒙版，定长记录之后紧跟一个 u32 基底图层 id。
// 用标记位而不是加长定长记录，旧文件（没有这一位）读法完全不变。
constexpr uint32_t kLayerFlagClip = 1u << 8;
constexpr uint32_t kLayerFlagMask = 0xFFu | kLayerFlagClip;

// 读档时的分配上限：任何一项超出都视为损坏，先于分配拒绝。
constexpr uint64_t kMaxDocumentNameBytes = 1ull << 20;
constexpr uint64_t kMaxMetadataBytes = 64ull << 20;
constexpr uint64_t kMaxLayerNameBytes = 1ull << 20;
constexpr uint64_t kMaxTextContentBytes = 4ull << 20;
constexpr uint64_t kMaxTextFamilyBytes = 1ull << 16;
constexpr uint64_t kMaxShapeBytes = 16ull << 20;
// 单条曲线形状的节点上限：正常绘制远到不了，超出视为损坏。
constexpr uint32_t kMaxShapePoints = 4096;

// FNV-1a 64 位：与项目内其它哈希同源，但这里按字节累积，作为整份文件的完整性校验。
constexpr uint64_t kFnvOffsetBasis = 14695981039346656037ull;
constexpr uint64_t kFnvPrime = 1099511628211ull;

uint64_t ChecksumUpdate(uint64_t hash, const uint8_t* data, std::size_t bytes) noexcept
{
    for (std::size_t i = 0; i < bytes; ++i)
    {
        hash ^= static_cast<uint64_t>(data[i]);
        hash *= kFnvPrime;
    }
    return hash;
}

void AppendBytes(std::vector<uint8_t>& out, const void* data, std::size_t bytes)
{
    const auto* begin = static_cast<const uint8_t*>(data);
    out.insert(out.end(), begin, begin + bytes);
}

void AppendU8(std::vector<uint8_t>& out, uint8_t value)
{
    out.push_back(value);
}

void AppendU16(std::vector<uint8_t>& out, uint16_t value)
{
    out.push_back(static_cast<uint8_t>(value & 0xFFu));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFFu));
}

void AppendU32(std::vector<uint8_t>& out, uint32_t value)
{
    for (int shift = 0; shift < 32; shift += 8)
    {
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFu));
    }
}

void AppendU64(std::vector<uint8_t>& out, uint64_t value)
{
    for (int shift = 0; shift < 64; shift += 8)
    {
        out.push_back(static_cast<uint8_t>((value >> shift) & 0xFFu));
    }
}

void AppendF32(std::vector<uint8_t>& out, float value)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    AppendU32(out, bits);
}

uint8_t ColorByte(float value)
{
    return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

void AppendColor(std::vector<uint8_t>& out, const gfx::Color& color)
{
    AppendU8(out, ColorByte(color.r));
    AppendU8(out, ColorByte(color.g));
    AppendU8(out, ColorByte(color.b));
    AppendU8(out, ColorByte(color.a));
}

gfx::Color ReadColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return { static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f,
             static_cast<float>(b) / 255.0f, static_cast<float>(a) / 255.0f };
}

class ByteReader final
{
public:
    ByteReader(const uint8_t* data, std::size_t size) noexcept : m_data(data), m_size(size) {}

    bool ReadU8(uint8_t& out)
    {
        if (Remaining() < 1)
        {
            return false;
        }
        out = m_data[m_offset++];
        return true;
    }

    bool ReadU16(uint16_t& out)
    {
        if (Remaining() < 2)
        {
            return false;
        }
        out = static_cast<uint16_t>(m_data[m_offset] | (m_data[m_offset + 1] << 8));
        m_offset += 2;
        return true;
    }

    bool ReadU32(uint32_t& out)
    {
        if (Remaining() < 4)
        {
            return false;
        }
        out = static_cast<uint32_t>(m_data[m_offset]) |
              (static_cast<uint32_t>(m_data[m_offset + 1]) << 8) |
              (static_cast<uint32_t>(m_data[m_offset + 2]) << 16) |
              (static_cast<uint32_t>(m_data[m_offset + 3]) << 24);
        m_offset += 4;
        return true;
    }

    bool ReadU64(uint64_t& out)
    {
        if (Remaining() < 8)
        {
            return false;
        }
        out = 0;
        for (int index = 0; index < 8; ++index)
        {
            out |= static_cast<uint64_t>(m_data[m_offset + static_cast<std::size_t>(index)])
                   << (index * 8);
        }
        m_offset += 8;
        return true;
    }

    bool ReadF32(float& out)
    {
        uint32_t bits = 0;
        if (!ReadU32(bits))
        {
            return false;
        }
        std::memcpy(&out, &bits, sizeof(out));
        return true;
    }

    bool ReadRaw(std::size_t bytes, const uint8_t*& out)
    {
        if (Remaining() < bytes)
        {
            return false;
        }
        out = m_data + m_offset;
        m_offset += bytes;
        return true;
    }

    bool Skip(std::size_t bytes)
    {
        if (Remaining() < bytes)
        {
            return false;
        }
        m_offset += bytes;
        return true;
    }

    bool ReadString(std::size_t bytes, std::wstring& out)
    {
        const uint8_t* data = nullptr;
        if (!ReadRaw(bytes, data))
        {
            return false;
        }
        out = core::ToUtf16(std::string_view(reinterpret_cast<const char*>(data), bytes));
        return true;
    }

    std::size_t Remaining() const noexcept { return m_size - m_offset; }

private:
    const uint8_t* m_data = nullptr;
    std::size_t m_size = 0;
    std::size_t m_offset = 0;
};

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

bool ValidTextSettings(const paint::TextLayerSettings& text)
{
    const auto inRange = [](float value)
    {
        return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
    };
    return std::isfinite(text.size) && text.size > 0.0f && text.size <= 100000.0f &&
           text.weight > 0 && text.weight <= 999 && text.align >= 0 && text.align <= 2 &&
           std::isfinite(text.originX) && std::isfinite(text.originY) &&
           std::isfinite(text.wrapWidth) && inRange(text.color.r) && inRange(text.color.g) &&
           inRange(text.color.b) && inRange(text.color.a);
}

bool ValidDocumentSize(int width, int height)
{
    return width > 0 && height > 0 && width <= kMaxDocumentExtent &&
           height <= kMaxDocumentExtent &&
           static_cast<long long>(width) * static_cast<long long>(height) <=
               kMaxDocumentPixels;
}

void BuildTextBlob(const paint::TextLayerSettings& text, std::vector<uint8_t>& out)
{
    const std::string content = core::ToUtf8(text.content);
    const std::string family = core::ToUtf8(text.family);
    AppendU32(out, static_cast<uint32_t>(content.size()));
    AppendU32(out, static_cast<uint32_t>(family.size()));
    AppendF32(out, text.size);
    AppendU32(out, static_cast<uint32_t>(text.weight));
    AppendU8(out, text.italic ? 1u : 0u);
    AppendU8(out, static_cast<uint8_t>(std::clamp(text.align, 0, 2)));
    AppendU16(out, 0);
    AppendColor(out, text.color);
    AppendF32(out, text.originX);
    AppendF32(out, text.originY);
    AppendF32(out, text.wrapWidth);
    AppendBytes(out, content.data(), content.size());
    AppendBytes(out, family.data(), family.size());
}

bool ReadTextBlob(const uint8_t* data, std::size_t bytes, paint::TextLayerSettings& text)
{
    ByteReader reader(data, bytes);
    uint32_t contentBytes = 0;
    uint32_t familyBytes = 0;
    uint32_t weight = 0;
    uint8_t italic = 0;
    uint8_t align = 0;
    uint16_t reserved = 0;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 0;
    if (!reader.ReadU32(contentBytes) || !reader.ReadU32(familyBytes) ||
        !reader.ReadF32(text.size) || !reader.ReadU32(weight) || !reader.ReadU8(italic) ||
        !reader.ReadU8(align) || !reader.ReadU16(reserved) || !reader.ReadU8(r) ||
        !reader.ReadU8(g) || !reader.ReadU8(b) || !reader.ReadU8(a) ||
        !reader.ReadF32(text.originX) || !reader.ReadF32(text.originY) ||
        !reader.ReadF32(text.wrapWidth))
    {
        return false;
    }
    if (contentBytes > kMaxTextContentBytes || familyBytes > kMaxTextFamilyBytes ||
        contentBytes + familyBytes > reader.Remaining())
    {
        return false;
    }
    if (!reader.ReadString(contentBytes, text.content) ||
        !reader.ReadString(familyBytes, text.family) || reader.Remaining() != 0)
    {
        return false;
    }
    text.weight = static_cast<int>(weight);
    text.italic = italic != 0;
    text.align = static_cast<int>(align);
    text.color = ReadColor(r, g, b, a);
    return ValidTextSettings(text);
}

bool ValidBrushValue(float value) noexcept
{
    return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
}

bool ValidVectorShape(const app::VectorShape& shape)
{
    if (shape.tool != app::kToolLine && shape.tool != app::kToolRect &&
        shape.tool != app::kToolEllipse && shape.tool != app::kToolCurve &&
        shape.tool != app::kToolPolyline)
    {
        return false;
    }
    if (!std::isfinite(shape.startX) || !std::isfinite(shape.startY) ||
        !std::isfinite(shape.endX) || !std::isfinite(shape.endY))
    {
        return false;
    }
    const bool multiPoint = shape.tool == app::kToolCurve || shape.tool == app::kToolPolyline;
    if (multiPoint && shape.points.size() < 2)
    {
        return false;
    }
    if (!multiPoint && !shape.points.empty())
    {
        return false;
    }
    if (shape.closed && shape.tool != app::kToolPolyline)
    {
        return false;
    }
    // 闭合多边形至少要三个顶点，两点闭合只会退化成来回重叠的一段。
    if (shape.closed && shape.points.size() < 3)
    {
        return false;
    }
    for (const app::VectorShape::CurvePoint& point : shape.points)
    {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
            !std::isfinite(point.handleX) || !std::isfinite(point.handleY))
        {
            return false;
        }
    }
    const paint::Brush& brush = shape.brush;
    return ValidBrushValue(shape.smoothness) && std::isfinite(shape.cornerRadius) &&
           shape.cornerRadius >= 0.0f && shape.cornerRadius <= 100000.0f &&
           std::isfinite(shape.thickness) && shape.thickness >= 0.0f &&
           shape.thickness <= 100000.0f &&
           std::isfinite(brush.radius) &&
           brush.radius > 0.0f && brush.radius <= 100000.0f &&
           ValidBrushValue(brush.hardness) && ValidBrushValue(brush.opacity) &&
           ValidBrushValue(brush.pressureSize) && ValidBrushValue(brush.pressureOpacity) &&
           std::isfinite(brush.pressureCurve) && brush.pressureCurve > 0.0f &&
           brush.pressureCurve <= 100.0f && ValidBrushValue(brush.tipTexture) &&
           ValidBrushValue(brush.paperTexture) && ValidBrushValue(brush.mixing) &&
           ValidBrushValue(brush.dilution) && ValidBrushValue(brush.colorExtend) &&
           ValidBrushValue(brush.color.r) && ValidBrushValue(brush.color.g) &&
           ValidBrushValue(brush.color.b) && ValidBrushValue(brush.color.a);
}

void BuildShapeBlob(const std::vector<app::VectorShape>& shapes, std::vector<uint8_t>& out)
{
    AppendU32(out, static_cast<uint32_t>(shapes.size()));
    for (const app::VectorShape& shape : shapes)
    {
        const paint::Brush& brush = shape.brush;
        AppendU32(out, static_cast<uint32_t>(shape.tool));
        AppendF32(out, shape.startX);
        AppendF32(out, shape.startY);
        AppendF32(out, shape.endX);
        AppendF32(out, shape.endY);
        AppendU8(out, shape.constrain ? 1u : 0u);
        AppendU8(out, 0);
        AppendU8(out, 0);
        AppendU8(out, 0);
        AppendF32(out, brush.radius);
        AppendF32(out, brush.hardness);
        AppendF32(out, brush.opacity);
        AppendF32(out, brush.pressureSize);
        AppendF32(out, brush.pressureOpacity);
        AppendF32(out, brush.pressureCurve);
        AppendF32(out, brush.tipTexture);
        AppendF32(out, brush.paperTexture);
        AppendF32(out, brush.mixing);
        AppendF32(out, brush.dilution);
        AppendF32(out, brush.colorExtend);
        AppendColor(out, brush.color);
        // 版本 3 起：曲线节点（锚点 + 出切线），其它工具写 0 个。
        AppendU32(out, static_cast<uint32_t>(shape.points.size()));
        for (const app::VectorShape::CurvePoint& point : shape.points)
        {
            AppendF32(out, point.x);
            AppendF32(out, point.y);
            AppendF32(out, point.handleX);
            AppendF32(out, point.handleY);
        }
        // 版本 4 起：曲线折线化平滑度；其它工具写默认值。
        AppendF32(out, shape.smoothness);
        // 版本 5 起：折线是否闭合；其它工具写 0。
        AppendU8(out, shape.closed ? 1u : 0u);
        // 版本 6 起：矩形/折线的圆角半径（文档像素）；其它工具写 0。
        AppendF32(out, shape.cornerRadius);
        // 版本 7 起：2D 挤出厚度（文档像素）；0 表示纯笔刷描边。
        AppendF32(out, shape.thickness);
    }
}

bool ReadShapeBlob(const uint8_t* data, std::size_t bytes, uint32_t version,
                   std::vector<app::VectorShape>& shapes)
{
    ByteReader reader(data, bytes);
    uint32_t count = 0;
    if (!reader.ReadU32(count) || count > static_cast<uint32_t>(kMaxLayerCount) * 64u)
    {
        return false;
    }
    shapes.clear();
    shapes.reserve(count);
    for (uint32_t index = 0; index < count; ++index)
    {
        app::VectorShape shape;
        uint32_t tool = 0;
        uint8_t constrain = 0;
        uint8_t reserved0 = 0;
        uint8_t reserved1 = 0;
        uint8_t reserved2 = 0;
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        uint8_t a = 0;
        paint::Brush& brush = shape.brush;
        if (!reader.ReadU32(tool) || !reader.ReadF32(shape.startX) ||
            !reader.ReadF32(shape.startY) || !reader.ReadF32(shape.endX) ||
            !reader.ReadF32(shape.endY) || !reader.ReadU8(constrain) ||
            !reader.ReadU8(reserved0) || !reader.ReadU8(reserved1) ||
            !reader.ReadU8(reserved2) || !reader.ReadF32(brush.radius) ||
            !reader.ReadF32(brush.hardness) || !reader.ReadF32(brush.opacity) ||
            !reader.ReadF32(brush.pressureSize) || !reader.ReadF32(brush.pressureOpacity) ||
            !reader.ReadF32(brush.pressureCurve) || !reader.ReadF32(brush.tipTexture) ||
            !reader.ReadF32(brush.paperTexture) || !reader.ReadF32(brush.mixing) ||
            !reader.ReadF32(brush.dilution) || !reader.ReadF32(brush.colorExtend) ||
            !reader.ReadU8(r) || !reader.ReadU8(g) || !reader.ReadU8(b) || !reader.ReadU8(a))
        {
            return false;
        }
        if (constrain > 1 || reserved0 != 0 || reserved1 != 0 || reserved2 != 0)
        {
            return false;
        }
        shape.tool = static_cast<int>(tool);
        shape.constrain = constrain != 0;
        brush.color = ReadColor(r, g, b, a);
        uint32_t pointCount = 0;
        if (version >= 3 && !reader.ReadU32(pointCount))
        {
            return false;
        }
        if (pointCount > kMaxShapePoints)
        {
            return false;
        }
        shape.points.resize(pointCount);
        for (app::VectorShape::CurvePoint& point : shape.points)
        {
            if (!reader.ReadF32(point.x) || !reader.ReadF32(point.y) ||
                !reader.ReadF32(point.handleX) || !reader.ReadF32(point.handleY))
            {
                return false;
            }
        }
        // 版本 4 之前的文件没有这个字段，按早期的固定采样密度读入。
        if (version >= 4 && !reader.ReadF32(shape.smoothness))
        {
            return false;
        }
        // 版本 5 之前的文件没有闭合标记，旧折线一律按开放折线读入。
        uint8_t closed = 0;
        if (version >= 5 && !reader.ReadU8(closed))
        {
            return false;
        }
        if (closed > 1)
        {
            return false;
        }
        shape.closed = closed != 0;
        // 版本 6 之前的文件没有圆角半径，按尖角读入。
        if (version >= 6 && !reader.ReadF32(shape.cornerRadius))
        {
            return false;
        }
        // 版本 7 之前的文件没有挤出厚度，按纯笔刷描边读入。
        if (version >= 7 && !reader.ReadF32(shape.thickness))
        {
            return false;
        }
        if (!ValidVectorShape(shape))
        {
            return false;
        }
        shapes.push_back(shape);
    }
    return reader.Remaining() == 0;
}

bool WriteAll(std::ofstream& out, const void* data, std::size_t bytes)
{
    if (bytes == 0)
    {
        return true;
    }
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(bytes));
    return static_cast<bool>(out);
}

} // namespace

bool ValidateDocumentFileData(const DocumentFileData& data, std::wstring& error)
{
    error.clear();
    if (!ValidDocumentSize(data.width, data.height))
    {
        error = L"文档尺寸超出范围";
        return false;
    }
    if (data.resolution < 1 || data.resolution > 100000 || data.resolutionUnit < 0 ||
        data.resolutionUnit > 1)
    {
        error = L"打印分辨率超出范围";
        return false;
    }
    const auto colorInRange = [](float value)
    {
        return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
    };
    if (!colorInRange(data.background.r) || !colorInRange(data.background.g) ||
        !colorInRange(data.background.b) || !colorInRange(data.background.a))
    {
        error = L"背景颜色超出范围";
        return false;
    }
    if (data.layers.empty() || data.layers.size() > static_cast<std::size_t>(kMaxLayerCount))
    {
        error = L"图层数量超出范围";
        return false;
    }
    if (data.activeLayer < 0 || data.activeLayer >= static_cast<int>(data.layers.size()))
    {
        error = L"活动图层下标无效";
        return false;
    }

    std::unordered_set<uint32_t> ids;
    uint32_t maxId = 0;
    for (std::size_t index = 0; index < data.layers.size(); ++index)
    {
        const LayerItem& layer = data.layers[index];
        if (layer.id == 0 || layer.id == std::numeric_limits<uint32_t>::max() ||
            !ids.insert(layer.id).second)
        {
            error = L"图层 id 无效或重复";
            return false;
        }
        maxId = std::max(maxId, layer.id);
        if (layer.parent != 0)
        {
            // 父级必须更早出现且是组：同时保证存储顺序与无环。
            bool parentOk = false;
            for (std::size_t previous = 0; previous < index; ++previous)
            {
                if (data.layers[previous].id == layer.parent)
                {
                    parentOk = data.layers[previous].group;
                    break;
                }
            }
            if (!parentOk)
            {
                error = L"图层的上级组无效";
                return false;
            }
        }
        if (layer.group)
        {
            if (layer.pixels != nullptr || layer.text != nullptr || !layer.shapes.empty() ||
                layer.kind != LayerKind::Raster)
            {
                error = L"组不能携带像素、文字或形状";
                return false;
            }
        }
        else
        {
            if (layer.pixels != nullptr &&
                (layer.pixels->Width() != data.width || layer.pixels->Height() != data.height))
            {
                error = L"图层像素尺寸与文档不一致";
                return false;
            }
            if (layer.text != nullptr && !ValidTextSettings(*layer.text))
            {
                error = L"文字图层参数无效";
                return false;
            }
            if (!layer.shapes.empty() &&
                (layer.kind != LayerKind::Vector || layer.text != nullptr))
            {
                error = L"矢量形状与图层类型不一致";
                return false;
            }
            for (const VectorShape& shape : layer.shapes)
            {
                if (!ValidVectorShape(shape))
                {
                    error = L"矢量形状参数无效";
                    return false;
                }
            }
        }
        if (!std::isfinite(layer.opacity) || layer.opacity < 0.0f || layer.opacity > 1.0f)
        {
            error = L"图层不透明度超出范围";
            return false;
        }
        if (layer.blend < paint::BlendMode::Normal || layer.blend >= paint::BlendMode::Count)
        {
            error = L"图层混合模式无效";
            return false;
        }
    }
    if (data.nextLayerNumber <= maxId)
    {
        error = L"下一个图层编号必须大于现有最大 id";
        return false;
    }
    // 剪贴关系必须指向真实存在的非组图层，且链上不能断开或成环。
    for (std::size_t index = 0; index < data.layers.size(); ++index)
    {
        const LayerItem& layer = data.layers[index];
        if (layer.clipBase == 0)
        {
            continue;
        }
        const int baseIndex = app::ResolveClipBase(data.layers, static_cast<int>(index));
        if (baseIndex < 0 || data.layers[static_cast<std::size_t>(baseIndex)].group)
        {
            error = L"剪贴蒙版基底无效";
            return false;
        }
    }
    return true;
}

bool SaveDocumentToFile(const std::wstring& path, const DocumentFileData& data,
                        std::wstring& error)
{
    error.clear();
    if (path.empty())
    {
        error = L"保存路径为空";
        return false;
    }
    if (!ValidateDocumentFileData(data, error))
    {
        return false;
    }

    const std::string documentName = core::ToUtf8(data.name);
    if (documentName.size() > kMaxDocumentNameBytes)
    {
        error = L"文档名过长";
        return false;
    }

    std::vector<uint8_t> metadata;
    metadata.reserve(data.layers.size() * (kLayerRecordBytes + 64));
    uint64_t pixelBytes = 0;
    for (const LayerItem& layer : data.layers)
    {
        const std::string name = core::ToUtf8(layer.name);
        if (name.size() > kMaxLayerNameBytes)
        {
            error = L"图层名过长";
            return false;
        }
        std::vector<uint8_t> textBlob;
        if (layer.text != nullptr)
        {
            const std::string content = core::ToUtf8(layer.text->content);
            const std::string family = core::ToUtf8(layer.text->family);
            if (content.size() > kMaxTextContentBytes || family.size() > kMaxTextFamilyBytes)
            {
                error = L"文字图层内容过长";
                return false;
            }
            BuildTextBlob(*layer.text, textBlob);
        }
        std::vector<uint8_t> shapeBlob;
        if (!layer.shapes.empty())
        {
            BuildShapeBlob(layer.shapes, shapeBlob);
            if (shapeBlob.size() > kMaxShapeBytes)
            {
                error = L"矢量形状数据过大";
                return false;
            }
        }

        uint32_t flags = 0;
        flags |= layer.group ? kLayerFlagGroup : 0u;
        flags |= layer.visible ? kLayerFlagVisible : 0u;
        flags |= layer.locked ? kLayerFlagLocked : 0u;
        flags |= layer.expanded ? kLayerFlagExpanded : 0u;
        flags |= layer.pixels != nullptr ? kLayerFlagHasPixels : 0u;
        flags |= textBlob.empty() ? 0u : kLayerFlagHasText;
        flags |= layer.kind == LayerKind::Vector ? kLayerFlagVector : 0u;
        flags |= shapeBlob.empty() ? 0u : kLayerFlagHasShapes;
        flags |= layer.clipBase != 0 ? kLayerFlagClip : 0u;

        AppendU32(metadata, layer.id);
        AppendU32(metadata, layer.parent);
        AppendU32(metadata, static_cast<uint32_t>(name.size()));
        AppendU32(metadata, static_cast<uint32_t>(textBlob.size()));
        AppendU32(metadata, flags);
        AppendU16(metadata, static_cast<uint16_t>(static_cast<int>(layer.blend)));
        AppendU16(metadata, 0);
        AppendF32(metadata, layer.opacity);
        AppendU32(metadata, static_cast<uint32_t>(shapeBlob.size()));
        // 剪贴基底紧跟定长记录，旧版本读到未知标记位会直接拒绝，不会误解字段位置。
        if (layer.clipBase != 0)
        {
            AppendU32(metadata, layer.clipBase);
        }
        AppendBytes(metadata, name.data(), name.size());
        AppendBytes(metadata, textBlob.data(), textBlob.size());
        AppendBytes(metadata, shapeBlob.data(), shapeBlob.size());

        if (layer.pixels != nullptr)
        {
            pixelBytes += static_cast<uint64_t>(data.width) * static_cast<uint64_t>(data.height) *
                          4ull;
        }
    }
    if (metadata.size() > kMaxMetadataBytes)
    {
        error = L"文档元数据过大";
        return false;
    }

    uint64_t checksum = kFnvOffsetBasis;
    checksum = ChecksumUpdate(checksum, reinterpret_cast<const uint8_t*>(documentName.data()),
                              documentName.size());
    checksum = ChecksumUpdate(checksum, metadata.data(), metadata.size());
    for (const LayerItem& layer : data.layers)
    {
        if (layer.pixels != nullptr)
        {
            checksum = ChecksumUpdate(checksum, layer.pixels->Pixels(),
                                      static_cast<std::size_t>(data.width) *
                                          static_cast<std::size_t>(data.height) * 4);
        }
    }

    std::vector<uint8_t> header;
    header.reserve(kHeaderBytes);
    AppendBytes(header, kDocumentFileMagic, 8);
    AppendU32(header, kDocumentFileVersion);
    AppendU32(header, static_cast<uint32_t>(kHeaderBytes));
    AppendU32(header, 0);
    AppendU32(header, static_cast<uint32_t>(data.width));
    AppendU32(header, static_cast<uint32_t>(data.height));
    AppendU32(header, static_cast<uint32_t>(data.layers.size()));
    AppendU32(header, static_cast<uint32_t>(data.activeLayer));
    AppendU32(header, data.nextLayerNumber);
    AppendU32(header, static_cast<uint32_t>(data.resolution));
    AppendU32(header, static_cast<uint32_t>(data.resolutionUnit));
    AppendColor(header, data.background);
    AppendU32(header, static_cast<uint32_t>(documentName.size()));
    AppendU64(header, metadata.size());
    AppendU64(header, pixelBytes);
    AppendU64(header, checksum);
    AppendU64(header, 0);
    AppendU64(header, 0);

    // 同目录临时文件 + 原子替换：中途失败时目标文件保持旧版本。
    std::filesystem::path target(path);
    const std::filesystem::path temp = target.wstring() +
                                       std::format(L".{}.tmp", GetCurrentProcessId());
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);

    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        error = L"无法创建文档文件";
        return false;
    }
    bool ok = WriteAll(out, header.data(), header.size()) &&
              WriteAll(out, documentName.data(), documentName.size()) &&
              WriteAll(out, metadata.data(), metadata.size());
    for (const LayerItem& layer : data.layers)
    {
        if (!ok)
        {
            break;
        }
        if (layer.pixels != nullptr)
        {
            ok = WriteAll(out, layer.pixels->Pixels(),
                          static_cast<std::size_t>(data.width) *
                              static_cast<std::size_t>(data.height) * 4);
        }
    }
    out.flush();
    ok = ok && static_cast<bool>(out);
    out.close();
    if (!ok)
    {
        std::filesystem::remove(temp, ignored);
        error = L"写入文档文件失败";
        return false;
    }

    unsigned long code = 0;
    if (!core::ReplaceFileAtomically(temp, target, code))
    {
        std::filesystem::remove(temp, ignored);
        error = std::format(L"无法替换文档文件（错误 {}）", code);
        return false;
    }
    return true;
}

bool LoadDocumentFromFile(const std::wstring& path, DocumentFileData& document,
                          std::wstring& error)
{
    error.clear();
    document = DocumentFileData{};

    std::ifstream in(std::filesystem::path(path), std::ios::binary);
    if (!in)
    {
        error = L"无法打开文档文件";
        return false;
    }
    in.seekg(0, std::ios::end);
    const std::streampos endPosition = in.tellg();
    if (endPosition < 0)
    {
        error = L"无法读取文档文件长度";
        return false;
    }
    const uint64_t fileBytes = static_cast<uint64_t>(endPosition);
    in.seekg(0, std::ios::beg);

    std::vector<uint8_t> header(kHeaderBytes);
    in.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(kHeaderBytes));
    if (in.gcount() != static_cast<std::streamsize>(kHeaderBytes))
    {
        error = L"文档文件不完整";
        return false;
    }

    ByteReader reader(header.data(), header.size());
    const uint8_t* magic = nullptr;
    uint32_t version = 0;
    uint32_t headerBytes = 0;
    uint32_t flags = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t layerCount = 0;
    uint32_t activeLayer = 0;
    uint32_t nextLayerNumber = 0;
    uint32_t resolution = 0;
    uint32_t resolutionUnit = 0;
    uint8_t backgroundR = 0;
    uint8_t backgroundG = 0;
    uint8_t backgroundB = 0;
    uint8_t backgroundA = 0;
    uint32_t nameBytes = 0;
    uint64_t metadataBytes = 0;
    uint64_t pixelBytes = 0;
    uint64_t checksum = 0;
    uint64_t reserved0 = 0;
    uint64_t reserved1 = 0;
    if (!reader.ReadRaw(8, magic) ||
        std::memcmp(magic, kDocumentFileMagic, 8) != 0 || !reader.ReadU32(version) ||
        !reader.ReadU32(headerBytes) || !reader.ReadU32(flags) || !reader.ReadU32(width) ||
        !reader.ReadU32(height) || !reader.ReadU32(layerCount) ||
        !reader.ReadU32(activeLayer) || !reader.ReadU32(nextLayerNumber) ||
        !reader.ReadU32(resolution) || !reader.ReadU32(resolutionUnit) ||
        !reader.ReadU8(backgroundR) || !reader.ReadU8(backgroundG) ||
        !reader.ReadU8(backgroundB) || !reader.ReadU8(backgroundA) ||
        !reader.ReadU32(nameBytes) || !reader.ReadU64(metadataBytes) ||
        !reader.ReadU64(pixelBytes) || !reader.ReadU64(checksum) ||
        !reader.ReadU64(reserved0) || !reader.ReadU64(reserved1))
    {
        error = L"不是有效的 StarLightGlaze 文档";
        return false;
    }
    // 版本 1 的图层记录尾部固定为 0，与版本 2 的形状长度字段兼容。
    if (version < 1 || version > kDocumentFileVersion)
    {
        error = std::format(L"不支持的文档版本：{}", version);
        return false;
    }
    if (headerBytes < kHeaderBytes || headerBytes > fileBytes || flags != 0 ||
        reserved0 != 0 || reserved1 != 0)
    {
        error = L"文档头部参数无效";
        return false;
    }
    if (!ValidDocumentSize(static_cast<int>(width), static_cast<int>(height)))
    {
        error = L"文档尺寸超出范围";
        return false;
    }
    if (layerCount == 0 || layerCount > static_cast<uint32_t>(kMaxLayerCount) ||
        activeLayer >= layerCount)
    {
        error = L"文档图层数量或活动图层无效";
        return false;
    }
    if (resolution == 0 || resolution > 100000 || resolutionUnit > 1)
    {
        error = L"文档分辨率无效";
        return false;
    }
    if (nameBytes > kMaxDocumentNameBytes || metadataBytes > kMaxMetadataBytes)
    {
        error = L"文档头部长度超出上限";
        return false;
    }
    const uint64_t payloadBytes = fileBytes - headerBytes;
    if (nameBytes > payloadBytes || metadataBytes > payloadBytes - nameBytes ||
        pixelBytes != payloadBytes - nameBytes - metadataBytes)
    {
        error = L"文档文件长度与头部不一致";
        return false;
    }

    // 头部之后是文档名与元数据；校验和也按这个范围先吃到像素之前。
    in.seekg(static_cast<std::streamoff>(headerBytes), std::ios::beg);
    std::vector<uint8_t> nameData(nameBytes);
    if (nameBytes > 0)
    {
        in.read(reinterpret_cast<char*>(nameData.data()),
                static_cast<std::streamsize>(nameBytes));
        if (in.gcount() != static_cast<std::streamsize>(nameBytes))
        {
            error = L"读取文档名失败";
            return false;
        }
    }
    std::vector<uint8_t> metadata(static_cast<std::size_t>(metadataBytes));
    if (metadataBytes > 0)
    {
        in.read(reinterpret_cast<char*>(metadata.data()),
                static_cast<std::streamsize>(metadataBytes));
        if (in.gcount() != static_cast<std::streamsize>(metadataBytes))
        {
            error = L"读取图层元数据失败";
            return false;
        }
    }

    std::vector<LayerItem> layers;
    layers.reserve(layerCount);
    std::vector<bool> pixelFlags;
    pixelFlags.reserve(layerCount);
    uint64_t expectedPixels = 0;
    ByteReader metaReader(metadata.data(), metadata.size());
    for (uint32_t index = 0; index < layerCount; ++index)
    {
        uint32_t id = 0;
        uint32_t parent = 0;
        uint32_t layerNameBytes = 0;
        uint32_t textBytes = 0;
        uint32_t layerFlags = 0;
        uint16_t blend = 0;
        uint16_t recordReserved = 0;
        float opacity = 0.0f;
        uint32_t shapeBytes = 0;
        // 剪贴基底：只有带 kLayerFlagClip 的记录才有，缺省 0 表示不剪贴。
        uint32_t clipBase = 0;
        if (!metaReader.ReadU32(id) || !metaReader.ReadU32(parent) ||
            !metaReader.ReadU32(layerNameBytes) || !metaReader.ReadU32(textBytes) ||
            !metaReader.ReadU32(layerFlags) || !metaReader.ReadU16(blend) ||
            !metaReader.ReadU16(recordReserved) || !metaReader.ReadF32(opacity) ||
            !metaReader.ReadU32(shapeBytes))
        {
            error = L"图层元数据不完整";
            return false;
        }
        if ((layerFlags & ~kLayerFlagMask) != 0 || recordReserved != 0 ||
            shapeBytes > kMaxShapeBytes || layerNameBytes > kMaxLayerNameBytes)
        {
            error = L"图层记录包含未知字段";
            return false;
        }
        // 版本 1 的记录尾部固定为 0，不允许借旧版本承载形状数据。
        if (version < 2 && shapeBytes != 0)
        {
            error = L"旧版本文件不能携带形状数据";
            return false;
        }
        const bool group = (layerFlags & kLayerFlagGroup) != 0;
        const bool hasPixels = (layerFlags & kLayerFlagHasPixels) != 0;
        const bool hasText = (layerFlags & kLayerFlagHasText) != 0;
        const bool isVector = (layerFlags & kLayerFlagVector) != 0;
        const bool hasShapes = (layerFlags & kLayerFlagHasShapes) != 0;
        if (group && (hasPixels || hasText || isVector || hasShapes))
        {
            error = L"组记录不能携带像素、文字或形状";
            return false;
        }
        if (hasText != (textBytes > 0))
        {
            error = L"文字记录长度与标记不一致";
            return false;
        }
        // 矢量层可以带像素缓存，但形状数据必须与矢量标记同时出现。
        if (hasShapes != (shapeBytes > 0) || (hasShapes && !isVector) ||
            (hasText && isVector))
        {
            error = L"矢量图层记录标记不一致";
            return false;
        }
        if ((layerFlags & kLayerFlagClip) != 0)
        {
            // 剪贴基底写在定长记录之后、名称之前；旧版本文件没有这一位，读法不变。
            if (version < 8)
            {
                error = L"旧版本文件不能携带剪贴关系";
                return false;
            }
            if (!metaReader.ReadU32(clipBase) || clipBase == 0)
            {
                error = L"剪贴蒙版关系无效";
                return false;
            }
        }
        if (blend >= static_cast<uint16_t>(paint::kBlendModeCount))
        {
            error = L"图层混合模式无效";
            return false;
        }
        if (!std::isfinite(opacity) || opacity < 0.0f || opacity > 1.0f)
        {
            error = L"图层不透明度无效";
            return false;
        }

        LayerItem layer;
        layer.id = id;
        layer.parent = parent;
        layer.group = group;
        layer.visible = (layerFlags & kLayerFlagVisible) != 0;
        layer.locked = (layerFlags & kLayerFlagLocked) != 0;
        layer.expanded = (layerFlags & kLayerFlagExpanded) != 0;
        layer.blend = static_cast<paint::BlendMode>(blend);
        layer.opacity = opacity;
        layer.clipBase = clipBase;
        if (!metaReader.ReadString(layerNameBytes, layer.name))
        {
            error = L"读取图层名失败";
            return false;
        }
        if (hasText)
        {
            const uint8_t* textData = nullptr;
            if (textBytes > kMaxTextContentBytes + kMaxTextFamilyBytes + kTextRecordBytes ||
                !metaReader.ReadRaw(textBytes, textData))
            {
                error = L"文字参数长度无效";
                return false;
            }
            auto text = std::make_shared<paint::TextLayerSettings>();
            if (!ReadTextBlob(textData, textBytes, *text))
            {
                error = L"文字参数无效";
                return false;
            }
            layer.text = std::move(text);
            layer.kind = app::LayerKind::Text;
        }
        if (hasShapes)
        {
            const uint8_t* shapeData = nullptr;
            if (!metaReader.ReadRaw(shapeBytes, shapeData) ||
                !ReadShapeBlob(shapeData, shapeBytes, version, layer.shapes))
            {
                error = L"形状数据无效";
                return false;
            }
        }
        if (isVector)
        {
            layer.kind = app::LayerKind::Vector;
        }
        if (hasPixels)
        {
            expectedPixels += static_cast<uint64_t>(width) * static_cast<uint64_t>(height) *
                              4ull;
        }
        pixelFlags.push_back(hasPixels);
        layers.push_back(std::move(layer));
    }
    if (metaReader.Remaining() != 0)
    {
        error = L"图层元数据存在多余内容";
        return false;
    }
    if (expectedPixels != pixelBytes)
    {
        error = L"像素数据长度与图层不一致";
        return false;
    }

    uint64_t actualChecksum = kFnvOffsetBasis;
    actualChecksum = ChecksumUpdate(actualChecksum, nameData.data(), nameData.size());
    actualChecksum = ChecksumUpdate(actualChecksum, metadata.data(), metadata.size());
    const std::size_t layerPixelBytes =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
    for (std::size_t index = 0; index < layers.size(); ++index)
    {
        if (!pixelFlags[index])
        {
            continue;
        }
        auto bitmap = std::make_shared<paint::BitmapLayer>();
        if (!bitmap->Reset(static_cast<int>(width), static_cast<int>(height)))
        {
            error = L"文档像素内存分配失败";
            return false;
        }
        in.read(reinterpret_cast<char*>(bitmap->WritablePixels()),
                static_cast<std::streamsize>(layerPixelBytes));
        if (in.gcount() != static_cast<std::streamsize>(layerPixelBytes))
        {
            error = L"读取图层像素失败";
            return false;
        }
        actualChecksum = ChecksumUpdate(actualChecksum, bitmap->Pixels(), layerPixelBytes);
        layers[index].pixels = std::move(bitmap);
    }
    if (actualChecksum != checksum)
    {
        error = L"文档校验失败，文件可能已损坏";
        return false;
    }

    DocumentFileData parsed;
    parsed.name = core::ToUtf16(
        std::string_view(reinterpret_cast<const char*>(nameData.data()), nameData.size()));
    parsed.width = static_cast<int>(width);
    parsed.height = static_cast<int>(height);
    parsed.resolution = static_cast<int>(resolution);
    parsed.resolutionUnit = static_cast<int>(resolutionUnit);
    parsed.background =
        ReadColor(backgroundR, backgroundG, backgroundB, backgroundA);
    parsed.layers = std::move(layers);
    parsed.activeLayer = static_cast<int>(activeLayer);
    parsed.nextLayerNumber = nextLayerNumber;
    if (!ValidateDocumentFileData(parsed, error))
    {
        return false;
    }
    document = std::move(parsed);
    return true;
}

bool IsDocumentFilePath(std::wstring_view path)
{
    return LowerExtension(path) == kDocumentFileExtension;
}

bool HasDocumentFileHeader(const std::wstring& path)
{
    std::ifstream in(std::filesystem::path(path), std::ios::binary);
    if (!in)
    {
        return false;
    }
    char magic[8] = {};
    in.read(magic, sizeof(magic));
    return in.gcount() == static_cast<std::streamsize>(sizeof(magic)) &&
           std::memcmp(magic, kDocumentFileMagic, sizeof(magic)) == 0;
}

std::wstring DocumentRecoveryFilePath()
{
    static const std::wstring directory = core::LocalDataDirectory();
    return directory + L"\\" + kDocumentRecoveryFileName;
}

} // namespace app
