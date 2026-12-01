#pragma once

#include <format>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>

namespace core
{

enum class LogLevel : int
{
    Trace = 0,
    Debug = 1,
    Info = 2,
    Warn = 3,
    Error = 4,
    Fatal = 5
};

// 进程级日志：线程安全，输出到 Debugger 与 %LOCALAPPDATA%\StarLightGlaze\logs 下的单次会话文件。
// 写入一行即刷新，保证崩溃前的日志不丢；日志量级很低的阶段无需缓冲策略。
class Log final
{
public:
    Log() = delete;

    static bool Initialize(std::wstring_view applicationName);
    static void Shutdown() noexcept;

    static void SetMinimumLevel(LogLevel level) noexcept;
    static LogLevel MinimumLevel() noexcept;
    static bool IsEnabled(LogLevel level) noexcept;

    static std::wstring FilePath();
    static std::string FilePathUtf8();

    template <typename... Args>
    static void Write(LogLevel level,
                      const std::source_location& location,
                      std::format_string<Args...> format,
                      Args&&... args)
    {
        if (!IsEnabled(level))
        {
            return;
        }
        WriteLine(level, std::format(format, std::forward<Args>(args)...), location);
    }

private:
    static void WriteLine(LogLevel level, std::string_view message, const std::source_location& location);
};

} // namespace core

#define SLG_LOG_TRACE(...) ::core::Log::Write(::core::LogLevel::Trace, std::source_location::current(), __VA_ARGS__)
#define SLG_LOG_DEBUG(...) ::core::Log::Write(::core::LogLevel::Debug, std::source_location::current(), __VA_ARGS__)
#define SLG_LOG_INFO(...)  ::core::Log::Write(::core::LogLevel::Info, std::source_location::current(), __VA_ARGS__)
#define SLG_LOG_WARN(...)  ::core::Log::Write(::core::LogLevel::Warn, std::source_location::current(), __VA_ARGS__)
#define SLG_LOG_ERROR(...) ::core::Log::Write(::core::LogLevel::Error, std::source_location::current(), __VA_ARGS__)
#define SLG_LOG_FATAL(...) ::core::Log::Write(::core::LogLevel::Fatal, std::source_location::current(), __VA_ARGS__)
