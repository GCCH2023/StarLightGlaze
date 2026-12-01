#include "ui/Clipboard.h"

#include <Windows.h>

#include <cstring>

// 剪贴板是唯一一处真正依赖平台能力的框架代码：别的文件都不碰 Win32。
// 归属窗口传 nullptr —— 剪贴板按任务归属即可，不需要哪个窗口做挂靠方，
// 这样框架不必持有 HWND，能力也不受窗口生命周期影响。
namespace ui
{

bool CopyTextToClipboard(std::wstring_view text)
{
    if (text.empty())
    {
        return false;
    }
    if (OpenClipboard(nullptr) == FALSE)
    {
        // 剪贴板被别的进程占着是常态（它可能在处理完消息后才释放）。
        // 重试会卡住界面，这里只当本次没复制成功。
        return false;
    }

    bool ok = false;
    if (EmptyClipboard() != FALSE)
    {
        const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes))
        {
            if (void* target = GlobalLock(memory))
            {
                std::memcpy(target, text.data(), text.size() * sizeof(wchar_t));
                static_cast<wchar_t*>(target)[text.size()] = L'\0';
                GlobalUnlock(memory);
                // 成功后所有权归系统，不能再 GlobalFree。
                if (SetClipboardData(CF_UNICODETEXT, memory) != nullptr)
                {
                    ok = true;
                    memory = nullptr;
                }
            }
            if (memory != nullptr)
            {
                GlobalFree(memory);
            }
        }
    }
    CloseClipboard();
    return ok;
}

bool ClipboardHasText()
{
    return IsClipboardFormatAvailable(CF_UNICODETEXT) != 0;
}

bool ReadClipboardText(std::wstring* out)
{
    if (out == nullptr || !ClipboardHasText())
    {
        return false;
    }
    if (OpenClipboard(nullptr) == FALSE)
    {
        return false;
    }

    bool ok = false;
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT))
    {
        if (const auto* source = static_cast<const wchar_t*>(GlobalLock(data)))
        {
            *out = source;
            GlobalUnlock(data);
            ok = !out->empty();
        }
    }
    CloseClipboard();
    return ok;
}

} // namespace ui
