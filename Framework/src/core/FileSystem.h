#pragma once

#include <string>

namespace core
{

// 文件落盘原语：实现放在 platform/<平台>/ 下，应用层经此门面访问。

// 同卷原子替换：先写临时文件再整体换名，失败时给出系统错误码。
bool ReplaceFileAtomically(const std::wstring& source, const std::wstring& target,
                           unsigned long& systemError);

// 在指定目录下创建唯一临时文件（与目标同卷，保证可原子替换），
// 返回完整路径；失败返回空并给出系统错误码。
std::wstring CreateUniqueTemporaryFile(const std::wstring& directory, const std::wstring& prefix,
                                       unsigned long& systemError);

} // namespace core
