#include "core/FileSystem.h"

#include <Windows.h>

#include <vector>

namespace core
{

bool ReplaceFileAtomically(const std::wstring& source, const std::wstring& target,
                           unsigned long& systemError)
{
    systemError = 0;
    if (MoveFileExW(source.c_str(), target.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE)
    {
        return true;
    }
    systemError = static_cast<unsigned long>(GetLastError());
    return false;
}

std::wstring CreateUniqueTemporaryFile(const std::wstring& directory, const std::wstring& prefix,
                                       unsigned long& systemError)
{
    systemError = 0;
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;)
    {
        const UINT written =
            GetTempFileNameW(directory.c_str(), prefix.c_str(), 0, buffer.data());
        if (written != 0)
        {
            return std::wstring(buffer.data());
        }
        // 路径超长时按 GetTempFileName 的返回需求扩容；其余错误直接上报。
        const DWORD code = GetLastError();
        if (code != ERROR_BUFFER_OVERFLOW || buffer.size() >= 32768)
        {
            systemError = static_cast<unsigned long>(code);
            return {};
        }
        buffer.resize(buffer.size() * 2);
    }
}

} // namespace core
