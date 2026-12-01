#pragma once

#include "gfx/Types.h"

#include <string>
#include <string_view>

namespace app
{

// 文件选择框的返回：filterIndex 是 1 起的过滤器序号，供保存时补默认扩展名。
struct PickedImageFile
{
    std::wstring path;
    unsigned filterIndex = 1;
};

// 返回 false 且 error 为空表示用户取消；否则 error 给出失败原因。
// 两种对话框的过滤器都从图像格式注册表生成，新增格式不需要改这里。
bool PickOpenImage(gfx::NativeWindow owner, PickedImageFile& result, std::string& error);
// suggestedName 是预填的建议文件名；用户在框里切换格式时同步改写它的扩展名。
bool PickSaveImage(gfx::NativeWindow owner, unsigned defaultFilterIndex,
                   std::wstring_view suggestedName, PickedImageFile& result, std::string& error);

// 原生文档：打开框同时列出 .slg 与所有可解码图像，保存框只写 .slg。
// 分开两个入口是为了让保存流程永远落到文档格式，不再受图像过滤器影响。
bool PickOpenDocument(gfx::NativeWindow owner, PickedImageFile& result, std::string& error);
bool PickSaveDocument(gfx::NativeWindow owner, std::wstring_view suggestedName,
                      PickedImageFile& result, std::string& error);

// 从过滤器模式串里取出第一个扩展名，例如 L"*.jpg;*.jpeg" → L".jpg"。
std::wstring ExtensionOfFilter(const std::wstring& pattern);

} // namespace app
