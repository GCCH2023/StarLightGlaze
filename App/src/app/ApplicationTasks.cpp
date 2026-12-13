#include "app/Application.h"

#include "app/ImageExport.h"
#include "core/Log.h"
#include "core/Text.h"

#include <algorithm>
#include <exception>
#include <memory>
#include <stdexcept>
#include <utility>

namespace app
{

core::TaskHandle Application::SubmitTask(
    std::function<void(const core::CancellationToken&)> work,
    std::function<void(const core::TaskCompletion&)> completion)
{
    return SubmitTask(
        [work = std::move(work)](const core::CancellationToken& token,
                                 const core::TaskProgressCallback&) mutable
        {
            work(token);
        },
        std::move(completion));
}

core::TaskHandle Application::SubmitTask(
    std::function<void(const core::CancellationToken&,
                       const core::TaskProgressCallback&)> work,
    std::function<void(const core::TaskCompletion&)> completion)
{
    if (!m_windowHost->NativeWindow())
    {
        return {};
    }
    return m_tasks.Submit(
        std::move(work), std::move(completion),
        [this]() { m_windowHost->PostTaskWake(); });
}

void Application::PumpTaskCompletions()
{
    core::TaskProgress progress;
    while (m_tasks.TryPopProgress(progress))
    {
        if (!m_processingTask || m_processingTask->Id() != progress.handle.Id())
        {
            continue;
        }
        m_processingStatus.progress = std::clamp(progress.value, 0.0f, 1.0f);
        Invalidate();
    }

    core::TaskCompletion completion;
    while (m_tasks.TryPopCompletion(completion))
    {
        if (!completion.callback)
        {
            continue;
        }
        try
        {
            completion.callback(completion);
        }
        catch (const std::exception& error)
        {
            SLG_LOG_ERROR("task completion callback failed: {}", error.what());
        }
        catch (...)
        {
            SLG_LOG_ERROR("task completion callback failed with an unknown exception");
        }
    }
}

void Application::ShutdownTasks()
{
    m_tasks.Shutdown();
    core::TaskCompletion completion;
    while (m_tasks.TryPopCompletion(completion))
    {
        completion.callback = nullptr;
    }
    m_exportTask.reset();
    m_processingTask.reset();
    m_processingStatus = {};
}

void Application::BeginProcessingTask(std::wstring label, core::TaskHandle handle)
{
    m_processingTask = std::move(handle);
    m_processingStatus.label = std::move(label);
    m_processingStatus.progress = 0.0f;
    m_processingStatus.cancelRequested = false;
    BuildLayout();
    Invalidate();
}

bool Application::FinishProcessingTask(const core::TaskHandle& handle)
{
    if (!m_processingTask || m_processingTask->Id() != handle.Id())
    {
        return false;
    }
    m_processingTask.reset();
    m_processingStatus = {};
    if (m_uiHost.Widgets().Focused() == app::widget::kProcessingCancel)
    {
        m_uiHost.Widgets().SetFocused(ui::kNoWidget);
    }
    if (m_uiHost.Widgets().Hovered() == app::widget::kProcessingCancel)
    {
        m_uiHost.Widgets().SetHovered(ui::kNoWidget);
    }
    BuildLayout();
    Invalidate();
    return true;
}

void Application::DetachProcessingTask()
{
    if (m_processingTask)
    {
        const core::TaskStatus status = m_processingTask->Status();
        if (status != core::TaskStatus::Succeeded && status != core::TaskStatus::Canceled &&
            status != core::TaskStatus::Failed)
        {
            m_processingTask->Cancel();
        }
        m_processingTask.reset();
    }
    m_processingStatus = {};
    if (m_uiHost.Widgets().Focused() == app::widget::kProcessingCancel)
    {
        m_uiHost.Widgets().SetFocused(ui::kNoWidget);
    }
    if (m_uiHost.Widgets().Hovered() == app::widget::kProcessingCancel)
    {
        m_uiHost.Widgets().SetHovered(ui::kNoWidget);
    }
    BuildLayout();
    Invalidate();
}

void Application::CancelProcessingTask()
{
    if (!m_processingTask || m_processingStatus.cancelRequested)
    {
        return;
    }
    const core::TaskStatus status = m_processingTask->Status();
    if (status == core::TaskStatus::Succeeded || status == core::TaskStatus::Canceled ||
        status == core::TaskStatus::Failed)
    {
        return;
    }
    m_processingTask->Cancel();
    m_processingStatus.cancelRequested = true;
    if (m_uiHost.Widgets().Focused() == app::widget::kProcessingCancel)
    {
        m_uiHost.Widgets().SetFocused(ui::kNoWidget);
    }
    if (m_uiHost.Widgets().Hovered() == app::widget::kProcessingCancel)
    {
        m_uiHost.Widgets().SetHovered(ui::kNoWidget);
    }
    BuildLayout();
    Invalidate();
    SLG_LOG_INFO("image processing cancel requested");
}

void Application::OnStatusBarClick(void* context, ui::WidgetId id)
{
    if (id == app::widget::kProcessingCancel)
    {
        static_cast<Application*>(context)->CancelProcessingTask();
    }
}

void Application::WaitForProcessingTask()
{
    if (!m_processingTask)
    {
        return;
    }
    const core::TaskHandle handle = *m_processingTask;
    handle.Wait();
    PumpTaskCompletions();
}

bool Application::QueueImageExport(const std::wstring& path, const paint::ImageCodec& codec,
                                   std::wstring& error)
{
    error.clear();
    if (m_exportTask)
    {
        error = L"已有图像导出任务正在进行，请稍候";
        return false;
    }

    struct ExportResult
    {
        ImageExportSnapshot snapshot;
        std::wstring error;
    };

    auto result = std::make_shared<ExportResult>();
    if (!CaptureImageExport(m_document, path, codec, result->snapshot, error))
    {
        return false;
    }

    core::TaskHandle handle = SubmitTask(
        [result](const core::CancellationToken& token)
        {
            std::wstring writeError;
            if (!WriteImageExport(result->snapshot, token, writeError))
            {
                result->error = std::move(writeError);
                throw std::runtime_error(core::ToUtf8(result->error));
            }
        },
        [this, result](const core::TaskCompletion& completion)
        {
            m_exportTask.reset();
            if (completion.status == core::TaskStatus::Succeeded)
            {
                return;
            }
            if (completion.status == core::TaskStatus::Canceled)
            {
                SLG_LOG_INFO("image export canceled");
                return;
            }

            std::wstring message = result->error;
            if (message.empty())
            {
                message = L"图像导出失败";
                if (completion.exception)
                {
                    try
                    {
                        std::rethrow_exception(completion.exception);
                    }
                    catch (const std::exception& error)
                    {
                        SLG_LOG_ERROR("image export task failed: {}", error.what());
                    }
                    catch (...)
                    {
                        SLG_LOG_ERROR("image export task failed with an unknown exception");
                    }
                }
            }
            SLG_LOG_ERROR("image export failed: {}", core::ToUtf8(message));
            ShowFileError(message);
        });
    if (!handle.IsValid())
    {
        error = L"无法启动图像导出任务";
        return false;
    }
    m_exportTask = handle;
    return true;
}

} // namespace app
