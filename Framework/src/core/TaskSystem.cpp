#include "core/TaskSystem.h"

#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace core
{

    struct TaskHandle::State
    {
        uint64_t id = 0;
        std::shared_ptr<std::atomic<bool>> cancelRequested =
            std::make_shared<std::atomic<bool>>(false);
        std::atomic<TaskStatus> status{ TaskStatus::Queued };
        std::exception_ptr exception;
        std::mutex waitMutex;
        std::condition_variable waitReady;
    };

    namespace
    {
        std::size_t DefaultWorkerCount()
        {
            const unsigned concurrency = std::thread::hardware_concurrency();
            const std::size_t available = concurrency == 0 ? 1 : concurrency;
            return std::max<std::size_t>(1, std::min<std::size_t>(4, available - 1));
        }
    } // namespace

    bool CancellationToken::IsCanceled() const noexcept
    {
        return m_state != nullptr && m_state->load(std::memory_order_acquire);
    }

    void CancellationToken::ThrowIfCancellationRequested() const
    {
        if (IsCanceled())
        {
            throw TaskCanceled{};
        }
    }

    CancellationToken::CancellationToken(std::shared_ptr<std::atomic<bool>> state) noexcept
        : m_state(std::move(state))
    {
    }

    TaskHandle::TaskHandle(std::shared_ptr<State> state) noexcept
        : m_state(std::move(state))
    {
    }

    uint64_t TaskHandle::Id() const noexcept
    {
        return m_state != nullptr ? m_state->id : 0;
    }

    TaskStatus TaskHandle::Status() const noexcept
    {
        return m_state != nullptr ? m_state->status.load(std::memory_order_acquire)
                                  : TaskStatus::Invalid;
    }

    void TaskHandle::Cancel() const noexcept
    {
        if (m_state != nullptr)
        {
            m_state->cancelRequested->store(true, std::memory_order_release);
        }
    }

    void TaskHandle::Wait() const
    {
        if (m_state == nullptr)
        {
            return;
        }
        std::unique_lock lock(m_state->waitMutex);
        m_state->waitReady.wait(lock, [this]()
                                {
                                    const TaskStatus current = Status();
                                    return current == TaskStatus::Succeeded ||
                                           current == TaskStatus::Canceled ||
                                           current == TaskStatus::Failed;
                                });
    }

    TaskSystem::TaskSystem(std::size_t workerCount)
    {
        const std::size_t count = workerCount == 0 ? DefaultWorkerCount() : workerCount;
        m_workers.reserve(count);
        try
        {
            for (std::size_t index = 0; index < count; ++index)
            {
                m_workers.emplace_back([this]() { WorkerLoop(); });
            }
        }
        catch (...)
        {
            {
                std::lock_guard lock(m_mutex);
                m_shutdown = true;
            }
            m_workReady.notify_all();
            for (auto& worker : m_workers)
            {
                worker.join();
            }
            throw;
        }
    }

    TaskSystem::~TaskSystem()
    {
        Shutdown();
    }

    TaskHandle TaskSystem::Submit(std::function<void(const CancellationToken&)> work,
                                  std::function<void(const TaskCompletion&)> callback,
                                  std::function<void()> wake)
    {
        return Submit(
            [work = std::move(work)](const CancellationToken& token,
                                     const TaskProgressCallback&) mutable
            {
                work(token);
            },
            std::move(callback), std::move(wake));
    }

    TaskHandle TaskSystem::Submit(
        std::function<void(const CancellationToken&, const TaskProgressCallback&)> work,
        std::function<void(const TaskCompletion&)> callback, std::function<void()> wake)
    {
        if (!work)
        {
            return {};
        }

        auto state = std::make_shared<TaskHandle::State>();
        WorkItem item{ TaskHandle(state), std::move(work), std::move(callback), std::move(wake) };
        const TaskHandle handle = item.handle;
        {
            std::lock_guard lock(m_mutex);
            if (m_shutdown)
            {
                return {};
            }
            state->id = m_nextId;
            m_active.emplace(m_nextId, state);
            ++m_nextId;
            try
            {
                m_queue.push_back(std::move(item));
            }
            catch (...)
            {
                m_active.erase(state->id);
                throw;
            }
        }
        m_workReady.notify_one();
        return handle;
    }

    void TaskSystem::Complete(WorkItem& item, TaskStatus status,
                              std::exception_ptr exception)
    {
        auto& state = item.handle.m_state;
        state->exception = exception;

        TaskCompletion completion;
        completion.handle = item.handle;
        completion.status = status;
        completion.exception = state->exception;
        completion.callback = std::move(item.callback);
        {
            std::lock_guard lock(m_mutex);
            m_active.erase(item.handle.Id());
            {
                std::lock_guard stateLock(state->waitMutex);
                state->status.store(status, std::memory_order_release);
            }
            state->waitReady.notify_all();
            m_completions.push_back(std::move(completion));
        }

        if (item.wake)
        {
            try
            {
                item.wake();
            }
            catch (...)
            {
                SLG_LOG_ERROR("task wake callback threw an exception");
            }
        }
    }

    void TaskSystem::ReportProgress(const WorkItem& item, ProgressThrottle& throttle,
                                    float value) noexcept
    {
        if (!std::isfinite(value))
        {
            return;
        }
        value = std::clamp(value, 0.0f, 1.0f);
        if (value <= throttle.lastValue)
        {
            return;
        }
        const auto now = std::chrono::steady_clock::now();
        if (value < 1.0f && value - throttle.lastValue < 0.01f &&
            now - throttle.lastTime < std::chrono::milliseconds(50))
        {
            return;
        }
        throttle.lastValue = value;
        throttle.lastTime = now;
        try
        {
            std::lock_guard lock(m_mutex);
            m_progress.push_back({ item.handle, value });
        }
        catch (...)
        {
            return;
        }
        if (item.wake)
        {
            try
            {
                item.wake();
            }
            catch (...)
            {
                SLG_LOG_ERROR("task progress wake callback threw an exception");
            }
        }
    }

    void TaskSystem::WorkerLoop()
    {
        for (;;)
        {
            WorkItem item;
            bool canceled = false;
            {
                std::unique_lock lock(m_mutex);
                m_workReady.wait(lock, [this]() { return m_shutdown || !m_queue.empty(); });
                if (m_queue.empty())
                {
                    return;
                }
                item = std::move(m_queue.front());
                m_queue.pop_front();
                canceled = item.handle.m_state->cancelRequested->load(std::memory_order_acquire);
                if (!canceled)
                {
                    item.handle.m_state->status.store(TaskStatus::Running,
                                                      std::memory_order_release);
                }
            }
            if (canceled)
            {
                Complete(item, TaskStatus::Canceled, {});
                continue;
            }

            try
            {
                const CancellationToken token(item.handle.m_state->cancelRequested);
                ProgressThrottle throttle;
                const TaskProgressCallback progress =
                    [this, &item, &throttle](float value) noexcept
                    {
                        ReportProgress(item, throttle, value);
                    };
                item.work(token, progress);
                Complete(item, TaskStatus::Succeeded, {});
            }
            catch (const TaskCanceled&)
            {
                Complete(item, TaskStatus::Canceled, {});
            }
            catch (...)
            {
                Complete(item, TaskStatus::Failed, std::current_exception());
            }
        }
    }

    bool TaskSystem::TryPopCompletion(TaskCompletion& completion)
    {
        std::lock_guard lock(m_mutex);
        if (m_completions.empty())
        {
            return false;
        }
        completion = std::move(m_completions.front());
        m_completions.pop_front();
        return true;
    }

    bool TaskSystem::TryPopProgress(TaskProgress& progress)
    {
        std::lock_guard lock(m_mutex);
        if (m_progress.empty())
        {
            return false;
        }
        progress = std::move(m_progress.front());
        m_progress.pop_front();
        return true;
    }

    void TaskSystem::Shutdown() noexcept
    {
        {
            std::lock_guard lock(m_mutex);
            if (m_shutdown)
            {
                return;
            }
            m_shutdown = true;
            for (const auto& [id, state] : m_active)
            {
                state->cancelRequested->store(true, std::memory_order_release);
            }
        }
        m_workReady.notify_all();
        for (auto& worker : m_workers)
        {
            if (worker.joinable())
            {
                worker.join();
            }
        }
        m_workers.clear();
        {
            std::lock_guard lock(m_mutex);
            m_progress.clear();
        }
    }

} // namespace core
