#pragma once

#include "gfx/Types.h"

#include <string>
#include <vector>

namespace ui
{

// 文件选择框的门面：过滤器由调用方组装，框架只负责系统对话框的交互与结果读取。
// 实现放在 platform/<平台>/ 下；应用层不出现任何 shell/COM 头。
struct FileDialogFilter
{
    std::wstring label;
    std::wstring pattern;
};

struct FileDialogOptions
{
    gfx::NativeWindow owner;
    bool save = false;
    // 仅另存为使用：预填的文件名，用户切换类型时同步改写扩展名。
    std::wstring suggestedName;
    std::vector<FileDialogFilter> filters;
    // 1 起；越界时回落到第一项。
    unsigned defaultFilterIndex = 1;
};

struct FileDialogResult
{
    std::wstring path;
    unsigned filterIndex = 1;
};

// 返回 false 且 error 为空表示用户取消；否则 error 给出失败原因。
bool ShowFileDialog(const FileDialogOptions& options, FileDialogResult& result,
                    std::string& error);

} // namespace ui
