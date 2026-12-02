#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace core
{

// 极简 key=value 配置：UTF-8 文本，一行一条，忽略空行与以 # 开头的注释。
// 读取时原样保留未识别的键，写回时按读取顺序输出，便于新旧版本共用同一份文件。
class Config final
{
public:
    // 文件不存在视为空配置并返回 true；只有真正的读取错误才返回 false。
    bool Load(const std::wstring& path);
    bool Save() const;
    // 首次写入时使用：记录路径后立刻保存。
    bool SaveTo(const std::wstring& path);

    void Set(std::wstring_view key, std::wstring_view value);
    void SetInt(std::wstring_view key, int value);
    void SetFloat(std::wstring_view key, float value);
    void SetBool(std::wstring_view key, bool value);

    // 键存在即返回 true，值为空串也算存在：调用方据此区分「没写过」和「写过空值」。
    bool Has(std::wstring_view key) const noexcept { return Find(key) != nullptr; }

    std::wstring Get(std::wstring_view key, std::wstring_view fallback = std::wstring{}) const;
    int GetInt(std::wstring_view key, int fallback) const;
    float GetFloat(std::wstring_view key, float fallback) const;
    bool GetBool(std::wstring_view key, bool fallback) const;

    // 整体丢弃当前内容，用于恢复默认设置。
    void Clear() noexcept { m_entries.clear(); }
    bool Empty() const noexcept { return m_entries.empty(); }
    const std::wstring& Path() const noexcept { return m_path; }

private:
    const std::wstring* Find(std::wstring_view key) const;

    std::wstring m_path;
    std::vector<std::pair<std::wstring, std::wstring>> m_entries;
};

// %LOCALAPPDATA%\StarLightGlaze，不存在时创建；失败时回退到临时目录。
std::wstring LocalDataDirectory();
// 工作区配置文件（窗口几何、面板尺寸等）的完整路径。
std::wstring WorkspacePath();

} // namespace core
