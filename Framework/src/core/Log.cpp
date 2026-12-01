#include "core/Log.h"
#include "core/Text.h"

#include <Windows.h>
#include <ShlObj.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <mutex>

namespace core
{
namespace
{
    std::mutex g_mutex;
    std::FILE* g_file = nullptr;
    std::wstring g_filePath;
    std::atomic<LogLevel> g_minimumLevel{ LogLevel::Info };
    std::atomic<bool> g_debuggerPresent{ false };

    const char* LevelTag(LogLevel level) noexcept
    {
        switch (level)
        {
        case LogLevel::Trace: return "T";
        case LogLevel::Debug: return "D";
        case LogLevel::Info:  return "I";
        case LogLevel::Warn:  return "W";
        case LogLevel::Error: return "E";
        case LogLevel::Fatal: return "F";
        }
        return "?";
    }

    std::wstring GetLogDirectory(std::wstring_view applicationName)
    {
        std::wstring base;
        PWSTR localAppData = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &localAppData)) &&
            localAppData != nullptr)
        {
            base.assign(localAppData);
            CoTaskMemFree(localAppData);
        }
        else
        {
            wchar_t tempPath[MAX_PATH] = {};
            const DWORD length = GetTempPathW(MAX_PATH, tempPath);
            base.assign(length > 0 && length < MAX_PATH ? tempPath : L".");
        }

        std::wstring directory = base;
        directory += L'\\';
        directory.append(applicationName);
        directory += L"\\logs";
        return directory;
    }

    // 调用方必须持有 g_mutex
    void WriteRaw(std::string_view text)
    {
        if (g_file == nullptr)
        {
            return;
        }
        std::fwrite(text.data(), 1, text.size(), g_file);
        std::fflush(g_file);
    }
}

bool Log::Initialize(std::wstring_view applicationName)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file != nullptr)
    {
        return true;
    }

    const std::filesystem::path directory = GetLogDirectory(applicationName);
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error)
    {
        return false;
    }

    SYSTEMTIME now{};
    GetLocalTime(&now);

    const std::string stem = std::format(
        "{}_{:04}{:02}{:02}_{:02}{:02}{:02}_{}",
        ToUtf8(applicationName),
        now.wYear, now.wMonth, now.wDay,
        now.wHour, now.wMinute, now.wSecond,
        GetCurrentProcessId());

    const std::filesystem::path filePath = directory / (ToUtf16(stem) + L".log");
    std::FILE* file = nullptr;
    if (_wfopen_s(&file, filePath.c_str(), L"wb") != 0 || file == nullptr)
    {
        return false;
    }

    g_file = file;
    g_filePath = filePath.wstring();
    g_debuggerPresent = IsDebuggerPresent() != FALSE;

    WriteRaw(std::format("==== {} session ====\n", ToUtf8(applicationName)));
    WriteRaw(std::format(
        "started: {:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03}\n",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds));
    WriteRaw(std::format(
        "process: {} ({}-bit)\n", GetCurrentProcessId(), static_cast<int>(sizeof(void*) * 8)));
    WriteRaw("--------------------------------------------\n");

    return true;
}

void Log::Shutdown() noexcept
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file == nullptr)
    {
        return;
    }
    WriteRaw("--------------------------------------------\n");
    std::fclose(g_file);
    g_file = nullptr;
}

void Log::SetMinimumLevel(LogLevel level) noexcept
{
    g_minimumLevel.store(level, std::memory_order_relaxed);
}

LogLevel Log::MinimumLevel() noexcept
{
    return g_minimumLevel.load(std::memory_order_relaxed);
}

bool Log::IsEnabled(LogLevel level) noexcept
{
    return static_cast<int>(level) >=
           static_cast<int>(g_minimumLevel.load(std::memory_order_relaxed));
}

std::wstring Log::FilePath()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_filePath;
}

std::string Log::FilePathUtf8()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return ToUtf8(g_filePath);
}

void Log::WriteLine(LogLevel level, std::string_view message, const std::source_location& location)
{
    SYSTEMTIME now{};
    GetLocalTime(&now);

    std::string_view file = location.file_name();
    const size_t separator = file.find_last_of("/\\");
    if (separator != std::string_view::npos)
    {
        file.remove_prefix(separator + 1);
    }

    const std::string line = std::format(
        "{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03} [{}] [{:>5}] {}:{} {}\n",
        now.wYear, now.wMonth, now.wDay,
        now.wHour, now.wMinute, now.wSecond, now.wMilliseconds,
        LevelTag(level),
        GetCurrentThreadId(),
        file,
        location.line(),
        message);

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_file == nullptr)
        {
            return;
        }
        WriteRaw(line);
    }

    if (g_debuggerPresent.load(std::memory_order_relaxed))
    {
        OutputDebugStringW(ToUtf16(line).c_str());
    }
}

} // namespace core
