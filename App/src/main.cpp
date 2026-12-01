#include <Windows.h>

#include <exception>

#include "app/Application.h"
#include "core/Log.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int showCommand)
{
    (void)showCommand;

    core::Log::SetMinimumLevel(core::LogLevel::Debug);
    const bool fileLogging = core::Log::Initialize(L"StarLightGlaze");
    SLG_LOG_INFO("StarLightGlaze starting (pid={}, logging={})",
                GetCurrentProcessId(), fileLogging ? "file" : "none");
    SLG_LOG_DEBUG("log file: {}", core::Log::FilePathUtf8());

    if (SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) == FALSE)
    {
        SLG_LOG_WARN("per-monitor DPI awareness unavailable (error {})",
                    static_cast<unsigned>(GetLastError()));
    }
    else
    {
        SLG_LOG_INFO("dpi awareness: per-monitor v2");
    }

    int exitCode = 1;
    try
    {
        app::Application application;
        if (!application.Initialize(L"StarLightGlaze", true))
        {
            SLG_LOG_ERROR("application initialization failed");
        }
        else
        {
            exitCode = application.Run();
        }
    }
    catch (const std::exception& error)
    {
        SLG_LOG_FATAL("unhandled exception: {}", error.what());
    }
    catch (...)
    {
        SLG_LOG_FATAL("unhandled exception of unknown type");
    }

    SLG_LOG_INFO("StarLightGlaze stopped (exit code {})", exitCode);
    core::Log::Shutdown();
    return exitCode;
}
