#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace core
{

    enum class TaskStatus
    {
        Invalid,
        Queued,
        Running,
        Succeeded,
        Canceled,
        Failed
    };

    class TaskCanceled : public std::exception
    {
    public:
        const char* what() const noexcept override { return "task canceled"; }
    };

    class CancellationToken
    {
    public:
        CancellationToken() noexcept = default;

        bool IsCanceled() const noexcept;
        void ThrowIfCancellationRequested() const;

    private:
        explicit CancellationToken(std::shared_ptr<std::atomic<bool>> state) noexcept;

        std::shared_ptr<std::atomic<bool>> m_state;
        friend class TaskSystem;
    };

    class TaskHandle
    {
    public:
        TaskHandle() noexcept = default;

        bool IsValid() const noexcept { return m_state != nullptr; }
        uint64_t Id() const noexcept;
        TaskStatus Status() const noexcept;
        void Cancel() const noexcept;
        void Wait() const;

    private:
        struct State;
        explicit TaskHandle(std::shared_ptr<State> state) noexcept;

        std::shared_ptr<State> m_state;
        friend class TaskSystem;
        friend class CancellationToken;
    };

    using TaskProgressCallback = std::function<void(float)>;

    struct TaskProgress
    {
        TaskHandle handle;
        float value = 0.0f;
    };

    struct TaskCompletion
    {
        TaskHandle handle;
        TaskStatus status = TaskStatus::Invalid;
        std::exception_ptr exception;
        std::function<void(const TaskCompletion&)> callback;
    };

    // 固定线程池只负责任务执行与完成交付，不知道窗口、文档或 GPU。
    class TaskSystem final
    {
    public:
        explicit TaskSystem(std::size_t workerCount = 0);
        ~TaskSystem();

        TaskSystem(const TaskSystem&) = delete;
        TaskSystem& operator=(const TaskSystem&) = delete;

        TaskHandle Submit(std::function<void(const CancellationToken&)> work,
                          std::function<void(const TaskCompletion&)> callback,
                          std::function<void()> wake = {});
        TaskHandle Submit(
            std::function<void(const CancellationToken&, const TaskProgressCallback&)> work,
            std::function<void(const TaskCompletion&)> callback,
            std::function<void()> wake = {});
        bool TryPopCompletion(TaskCompletion& completion);
        bool TryPopProgress(TaskProgress& progress);
        // 仅由控制线程调用；取消全部任务并等待 worker 退出，可重复调用。
        void Shutdown() noexcept;

    private:
        struct WorkItem
        {
            TaskHandle handle;
            std::function<void(const CancellationToken&, const TaskProgressCallback&)> work;
            std::function<void(const TaskCompletion&)> callback;
            std::function<void()> wake;
        };

        struct ProgressThrottle
        {
            float lastValue = -1.0f;
            std::chrono::steady_clock::time_point lastTime{};
        };

        void Complete(WorkItem& item, TaskStatus status, std::exception_ptr exception);
        void ReportProgress(const WorkItem& item, ProgressThrottle& throttle, float value) noexcept;
        void WorkerLoop();

        mutable std::mutex m_mutex;
        std::condition_variable m_workReady;
        std::deque<WorkItem> m_queue;
        std::deque<TaskCompletion> m_completions;
        std::deque<TaskProgress> m_progress;
        std::unordered_map<uint64_t, std::shared_ptr<TaskHandle::State>> m_active;
        std::vector<std::thread> m_workers;
        uint64_t m_nextId = 1;
        bool m_shutdown = false;
    };

} // namespace core
