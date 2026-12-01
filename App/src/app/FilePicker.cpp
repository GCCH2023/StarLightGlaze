#include "app/FilePicker.h"

#include "app/DocumentFile.h"
#include "paint/ImageCodec.h"

#include "ui/FileDialog.h"

#include <utility>
#include <vector>

namespace app
{
namespace
{

bool ShowPicker(gfx::NativeWindow owner, bool save, const std::vector<paint::FileFilter>& filters,
                unsigned defaultFilterIndex, std::wstring_view suggestedName,
                PickedImageFile& result, std::string& error)
{
    ui::FileDialogOptions options;
    options.owner = owner;
    options.save = save;
    options.suggestedName = std::wstring(suggestedName);
    options.filters.reserve(filters.size());
    for (const paint::FileFilter& filter : filters)
    {
        options.filters.push_back({ filter.label, filter.pattern });
    }
    options.defaultFilterIndex = defaultFilterIndex;

    ui::FileDialogResult picked;
    if (!ui::ShowFileDialog(options, picked, error))
    {
        return false;
    }
    result.path = std::move(picked.path);
    result.filterIndex = picked.filterIndex;
    return true;
}

// 打开文档时把原生文档与图像放在同一张列表里：首项合并两类模式串，
// 其后依次是原生文档、全部图像与各具体格式。
std::vector<paint::FileFilter> DocumentOpenFilters()
{
    const auto& registry = paint::ImageCodecRegistry::Instance();
    const std::vector<paint::FileFilter> images = registry.OpenFilters();
    std::wstring all = L"*";
    all += kDocumentFileExtension;
    for (const auto& filter : images)
    {
        if (!filter.pattern.empty())
        {
            all += L';';
            all += filter.pattern;
        }
    }

    std::vector<paint::FileFilter> filters;
    filters.reserve(images.size() + 2);
    filters.push_back({ L"StarLightGlaze 文档与图像", std::move(all) });
    filters.push_back({ L"StarLightGlaze 文档", std::wstring(L"*") + kDocumentFileExtension });
    for (const auto& filter : images)
    {
        filters.push_back(filter);
    }
    return filters;
}

} // namespace

bool PickOpenImage(gfx::NativeWindow owner, PickedImageFile& result, std::string& error)
{
    return ShowPicker(owner, false, paint::ImageCodecRegistry::Instance().OpenFilters(), 1, {},
                      result, error);
}

bool PickSaveImage(gfx::NativeWindow owner, unsigned defaultFilterIndex,
                   std::wstring_view suggestedName, PickedImageFile& result, std::string& error)
{
    return ShowPicker(owner, true, paint::ImageCodecRegistry::Instance().SaveFilters(),
                      defaultFilterIndex, suggestedName, result, error);
}

bool PickOpenDocument(gfx::NativeWindow owner, PickedImageFile& result, std::string& error)
{
    return ShowPicker(owner, false, DocumentOpenFilters(), 1, {}, result, error);
}

bool PickSaveDocument(gfx::NativeWindow owner, std::wstring_view suggestedName,
                      PickedImageFile& result, std::string& error)
{
    const std::vector<paint::FileFilter> filters{
        { L"StarLightGlaze 文档", std::wstring(L"*") + kDocumentFileExtension },
    };
    return ShowPicker(owner, true, filters, 1, suggestedName, result, error);
}

std::wstring ExtensionOfFilter(const std::wstring& pattern)
{
    const std::size_t dot = pattern.find(L'.');
    if (dot == std::wstring::npos)
    {
        return {};
    }
    std::size_t end = dot + 1;
    while (end < pattern.size() && pattern[end] != L';' && pattern[end] != L'*')
    {
        ++end;
    }
    return pattern.substr(dot, end - dot);
}

} // namespace app
