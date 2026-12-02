#pragma once

// Application.cpp 拆分后的共享内部工具：仅应用层内部使用，不属于公开接口。

#include "app/Command.h"
#include "app/FilePicker.h"
#include "paint/BitmapLayer.h"
#include "paint/ImageCodec.h"
#include "ui/Menu.h"
#include "ui/ValueScale.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace app
{

    // 历史面板行 id 的高段起点：与图层 id（1..32）拉开距离，两类行不会互相命中。
    // 上界受 ListView 的 kMaxRowId 约束，余量约 52 万步。
    inline constexpr uint32_t kHistoryRowIdBase = 0x80000;

    inline constexpr int kDefaultClientWidth = 1400;
    inline constexpr int kDefaultClientHeight = 880;
    inline constexpr int kMinClientWidth = 960;
    inline constexpr int kMinClientHeight = 640;

    // 笔刷大小与属性面板滑杆共用这一条两段曲线：小半径占据轨道前半段，便于细调。
    // 快捷键步进要按同一条曲线反算滑杆位置，否则两处会各说各话。
    inline const ui::UnitCurve kBrushSizeCurve{ 0.25f };

    // 命令式步进比例：普通步进一次约 1/4 档，Shift 细调约 1/16 档。
    inline constexpr float kBrushStepCoarse = 1.25f;
    inline constexpr float kBrushStepFine = 1.06f;

    inline ui::MenuEntry MenuItem(std::wstring label, std::wstring shortcut, Command command,
                                  bool enabled = true, bool checked = false, wchar_t mnemonic = 0,
                                  std::wstring tag = {})
    {
        ui::MenuEntry entry;
        entry.label = std::move(label);
        entry.shortcut = std::move(shortcut);
        entry.command = static_cast<int>(command);
        entry.enabled = enabled;
        entry.checked = checked;
        entry.mnemonic = mnemonic;
        entry.tag = std::move(tag);
        return entry;
    }

    inline ui::MenuEntry MenuSeparator()
    {
        ui::MenuEntry entry;
        entry.separator = true;
        return entry;
    }

    inline ui::MenuEntry MenuSubmenu(std::wstring label, std::vector<ui::MenuEntry> children,
                                     wchar_t mnemonic = 0)
    {
        ui::MenuEntry entry;
        entry.label = std::move(label);
        entry.children = std::move(children);
        entry.mnemonic = mnemonic;
        return entry;
    }

    struct NewDocSizePreset
    {
        const wchar_t* label;
        int width;
        int height;
    };

    // 预设尺寸以像素为单位；下标 0 是「自定义」，不携带尺寸。
    inline constexpr NewDocSizePreset kNewDocSizePresets[] = {
        { L"自定义", 0, 0 },
        { L"512 × 512", 512, 512 },
        { L"640 × 480", 640, 480 },
        { L"800 × 600", 800, 600 },
        { L"1024 × 768", 1024, 768 },
        { L"1280 × 720", 1280, 720 },
        { L"1920 × 1080", 1920, 1080 },
        { L"2560 × 1440", 2560, 1440 },
        { L"3840 × 2160", 3840, 2160 },
        { L"A4 (2480 × 3508)", 2480, 3508 },
        { L"A3 (3508 × 4961)", 3508, 4961 },
    };

    inline constexpr int kNewDocSizePresetCount =
        static_cast<int>(sizeof(kNewDocSizePresets) / sizeof(kNewDocSizePresets[0]));

    // 画布取色：取该点「图层 over 文档背景」的可见颜色，与保存/导出的合成
    // 口径一致；棋盘格只是透明指示，不参与取色。全透明点没有可吸的颜色。
    inline bool SampleDocumentColor(const paint::BitmapLayer& layer, const gfx::Color& background,
                                    int x, int y, gfx::Color& out)
    {
        if (x < 0 || y < 0 || x >= layer.Width() || y >= layer.Height() ||
            layer.Pixels() == nullptr)
        {
            return false;
        }
        const size_t index =
            (static_cast<size_t>(y) * static_cast<size_t>(layer.Width()) +
             static_cast<size_t>(x)) * 4;
        const uint8_t* pixel = layer.Pixels() + index;
        const float la = static_cast<float>(pixel[3]) / 255.0f;
        const float ba = std::clamp(background.a, 0.0f, 1.0f);
        const float outA = la + ba * (1.0f - la);
        if (outA <= 0.0f)
        {
            return false;
        }
        const float k = ba * (1.0f - la);
        const auto channel = [](float value) { return std::clamp(value, 0.0f, 1.0f); };
        out.r = channel((static_cast<float>(pixel[0]) / 255.0f * la +
                         background.r * k) / outA);
        out.g = channel((static_cast<float>(pixel[1]) / 255.0f * la +
                         background.g * k) / outA);
        out.b = channel((static_cast<float>(pixel[2]) / 255.0f * la +
                         background.b * k) / outA);
        out.a = outA;
        return true;
    }

    // 保存过滤器的 label 取自 CodecInfo::name，据此反查编码器。
    inline const paint::ImageCodec* CodecForSaveFilter(
        const std::vector<paint::FileFilter>& filters, unsigned index)
    {
        if (index < 1 || index > filters.size())
        {
            return nullptr;
        }
        for (const auto& codec : paint::ImageCodecRegistry::Instance().Codecs())
        {
            if (codec->Info().canEncode && codec->Info().name == filters[index - 1].label)
            {
                return codec.get();
            }
        }
        return nullptr;
    }

    // 文档名可能来自用户输入：去掉 Windows 文件名不允许的字符与首尾空格/点。
    inline std::wstring SanitizeFileStem(std::wstring_view name)
    {
        std::wstring stem;
        stem.reserve(name.size());
        for (const wchar_t ch : name)
        {
            const bool invalid = ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' ||
                                 ch == L'?' || ch == L'"' || ch == L'<' || ch == L'>' ||
                                 ch == L'|' || ch < 0x20;
            stem.push_back(invalid ? L'_' : ch);
        }
        while (!stem.empty() && (stem.back() == L' ' || stem.back() == L'.'))
        {
            stem.pop_back();
        }
        const std::size_t begin = stem.find_first_not_of(L' ');
        stem.erase(0, begin == std::wstring::npos ? stem.size() : begin);
        if (stem.empty())
        {
            stem = L"未命名";
        }
        return stem;
    }

    // 另存为的建议名：当前文档名 + 默认过滤器对应格式的首选扩展名。
    inline std::wstring SuggestedSaveFileName(std::wstring_view documentName, unsigned filterIndex)
    {
        const std::vector<paint::FileFilter> filters =
            paint::ImageCodecRegistry::Instance().SaveFilters();
        if (filters.empty())
        {
            return SanitizeFileStem(documentName);
        }
        const unsigned index =
            filterIndex >= 1 && filterIndex <= filters.size() ? filterIndex : 1;
        return SanitizeFileStem(documentName) + ExtensionOfFilter(filters[index - 1].pattern);
    }

    // 纯逻辑：把对话框给出的路径与过滤器序号解析成最终路径和编码器。
    // preferred 是导出子菜单指定的格式；用户改了过滤器时以改后的选择为准。
    inline bool ResolveSaveTarget(const std::wstring& pickedPath, unsigned defaultFilterIndex,
                                  unsigned pickedFilterIndex, const paint::ImageCodec* preferred,
                                  const std::wstring& suggestedStem, std::wstring& path,
                                  const paint::ImageCodec*& codec, std::wstring& error)
    {
        error.clear();
        codec = nullptr;
        path = pickedPath;
        const auto& registry = paint::ImageCodecRegistry::Instance();
        const std::vector<paint::FileFilter> filters = registry.SaveFilters();

        const paint::ImageCodec* target = nullptr;
        if (preferred != nullptr && preferred->Info().canEncode)
        {
            target = pickedFilterIndex == defaultFilterIndex
                         ? preferred
                         : CodecForSaveFilter(filters, pickedFilterIndex);
        }
        if (target == nullptr && !suggestedStem.empty() &&
            std::filesystem::path(path).stem().wstring() == suggestedStem)
        {
            // 建议名未被改动时，最终格式以用户在框里选择的过滤器为准。
            target = CodecForSaveFilter(filters, pickedFilterIndex);
        }
        if (target != nullptr && !target->Info().extensions.empty() &&
            registry.EncoderFor(path) != target)
        {
            // 菜单已指定格式：把遗留的或错误的扩展名换成该格式的首选扩展名。
            const std::wstring extension = std::filesystem::path(path).extension().wstring();
            if (!extension.empty())
            {
                path.erase(path.size() - extension.size());
            }
            path += target->Info().extensions.front();
        }

        codec = registry.EncoderFor(path);
        if (codec == nullptr && pickedFilterIndex >= 1 &&
            pickedFilterIndex <= filters.size())
        {
            // 用户没写扩展名时，按所选过滤器补上该格式的默认扩展名。
            const std::wstring extension =
                ExtensionOfFilter(filters[pickedFilterIndex - 1].pattern);
            if (!extension.empty())
            {
                path += extension;
                codec = registry.EncoderFor(path);
            }
        }
        if (codec == nullptr)
        {
            error = L"所选格式暂不支持写入";
        }
        return codec != nullptr;
    }

} // namespace app
