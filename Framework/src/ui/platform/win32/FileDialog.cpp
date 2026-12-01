#include "ui/FileDialog.h"

#include "core/Log.h"

#include <shobjidl_core.h>
#include <wrl/client.h>

#include <atomic>
#include <filesystem>
#include <format>
#include <memory>
#include <string_view>
#include <utility>

namespace ui
{
namespace
{

using Microsoft::WRL::ComPtr;

// 打开与另存为各有自己的持久状态：不区分时 shell 会把上次打开的文件名
// 带进另存为的「文件名」框。GUID 必须在创建对话框后立刻设置。
constexpr GUID kOpenPickerState{
    0x6f1c2a40, 0x5b73, 0x4c8e, { 0x9a, 0x31, 0x64, 0x0d, 0x77, 0x2e, 0x1b, 0x55 } };
constexpr GUID kSavePickerState{
    0x3d84e217, 0x0c6a, 0x4f91, { 0x8b, 0x62, 0x15, 0xcf, 0x40, 0x9a, 0xd3, 0x08 } };

// 从过滤器模式串里取出第一个扩展名，例如 L"*.jpg;*.jpeg" → L".jpg"。
// 另存为切换类型时靠它改写建议名的扩展名。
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

// 保存框切换「保存类型」时，把仍保持建议名的输入同步到新格式的扩展名。
// 由 unique_ptr 持有：COM 只通过 AddRef/Release 计数，不负责释放这个栈外对象。
class SaveNameEvents final : public IFileDialogEvents
{
public:
    SaveNameEvents(std::wstring stem, std::vector<std::wstring> extensions)
        : m_stem(std::move(stem)), m_extensions(std::move(extensions))
    {
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** out) override
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IFileDialogEvents))
        {
            *out = static_cast<IFileDialogEvents*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++m_refCount; }
    STDMETHODIMP_(ULONG) Release() override { return --m_refCount; }

    STDMETHODIMP OnFileOk(IFileDialog*) override { return S_OK; }
    STDMETHODIMP OnFolderChanging(IFileDialog*, IShellItem*) override { return S_OK; }
    STDMETHODIMP OnFolderChange(IFileDialog*) override { return S_OK; }
    STDMETHODIMP OnSelectionChange(IFileDialog*) override { return S_OK; }
    STDMETHODIMP OnShareViolation(IFileDialog*, IShellItem*,
                                  FDE_SHAREVIOLATION_RESPONSE*) override
    {
        return S_OK;
    }
    STDMETHODIMP OnOverwrite(IFileDialog*, IShellItem*, FDE_OVERWRITE_RESPONSE*) override
    {
        return S_OK;
    }
    STDMETHODIMP OnTypeChange(IFileDialog* dialog) override
    {
        if (dialog == nullptr || m_stem.empty())
        {
            return S_OK;
        }
        unsigned index = 0;
        if (FAILED(dialog->GetFileTypeIndex(&index)) || index < 1 ||
            index > m_extensions.size())
        {
            return S_OK;
        }
        PWSTR current = nullptr;
        if (FAILED(dialog->GetFileName(&current)) || current == nullptr)
        {
            return S_OK;
        }
        const std::wstring name(current);
        CoTaskMemFree(current);
        // 用户已改写过名字时不再碰输入框，交给保存路径解析按扩展名兜底。
        if (std::filesystem::path(name).stem().wstring() == m_stem)
        {
            const std::wstring updated = m_stem + m_extensions[index - 1];
            dialog->SetFileName(updated.c_str());
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> m_refCount{ 1 };
    std::wstring m_stem;
    std::vector<std::wstring> m_extensions;
};

} // namespace

bool ShowFileDialog(const FileDialogOptions& options, FileDialogResult& result,
                    std::string& error)
{
    error.clear();
    if (options.filters.empty())
    {
        error = "no file format is registered";
        return false;
    }

    std::vector<COMDLG_FILTERSPEC> specs;
    specs.reserve(options.filters.size());
    for (const FileDialogFilter& filter : options.filters)
    {
        specs.push_back({ filter.label.c_str(), filter.pattern.c_str() });
    }

    ComPtr<IFileDialog> dialog;
    const HRESULT created = CoCreateInstance(
        options.save ? __uuidof(FileSaveDialog) : __uuidof(FileOpenDialog), nullptr,
        CLSCTX_INPROC_SERVER, __uuidof(IFileDialog),
        reinterpret_cast<void**>(dialog.GetAddressOf()));
    if (FAILED(created))
    {
        error = std::format("file dialog creation failed (0x{:08X})",
                            static_cast<unsigned>(created));
        return false;
    }
    if (FAILED(dialog->SetClientGuid(options.save ? kSavePickerState : kOpenPickerState)))
    {
        SLG_LOG_WARN("file dialog: isolating persisted state failed");
    }

    FILEOPENDIALOGOPTIONS flags = 0;
    dialog->GetOptions(&flags);
    flags |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR;
    flags |= options.save ? (FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST)
                          : (FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    dialog->SetOptions(flags);
    dialog->SetFileTypes(static_cast<UINT>(specs.size()), specs.data());
    const unsigned index =
        options.defaultFilterIndex >= 1 &&
                options.defaultFilterIndex <= static_cast<unsigned>(options.filters.size())
            ? options.defaultFilterIndex
            : 1;
    dialog->SetFileTypeIndex(index);
    std::unique_ptr<SaveNameEvents> saveEvents;
    DWORD adviseCookie = 0;
    if (options.save)
    {
        if (!options.suggestedName.empty() &&
            FAILED(dialog->SetFileName(options.suggestedName.c_str())))
        {
            SLG_LOG_WARN("file dialog: setting suggested file name failed");
        }
        std::vector<std::wstring> extensions;
        extensions.reserve(options.filters.size());
        for (const FileDialogFilter& filter : options.filters)
        {
            extensions.push_back(ExtensionOfFilter(filter.pattern));
        }
        saveEvents = std::make_unique<SaveNameEvents>(
            std::filesystem::path(options.suggestedName).stem().wstring(),
            std::move(extensions));
        if (FAILED(dialog->Advise(saveEvents.get(), &adviseCookie)))
        {
            adviseCookie = 0;
            SLG_LOG_WARN("file dialog: type change events unavailable");
        }
    }

    const HWND owner = static_cast<HWND>(options.owner.handle);
    const HRESULT shown = dialog->Show(owner);
    if (adviseCookie != 0)
    {
        dialog->Unadvise(adviseCookie);
    }
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        return false;
    }
    if (FAILED(shown))
    {
        error = std::format("file dialog failed (0x{:08X})", static_cast<unsigned>(shown));
        return false;
    }

    ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(item.GetAddressOf())))
    {
        error = "file dialog returned no selection";
        return false;
    }
    PWSTR displayName = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &displayName)) || displayName == nullptr)
    {
        error = "cannot resolve selected file path";
        return false;
    }
    result.path = displayName;
    CoTaskMemFree(displayName);
    unsigned selectedIndex = index;
    dialog->GetFileTypeIndex(&selectedIndex);
    result.filterIndex = selectedIndex;
    return true;
}

} // namespace ui
