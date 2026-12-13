#pragma once

#include <cstddef>
#include <condition_variable>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    // A small, engine-owned worker pool. Shutdown drains accepted work before joining.
    class JobSystem final
    {
    public:
        JobSystem() = default;
        ~JobSystem();

        JobSystem(const JobSystem&) = delete;
        JobSystem& operator=(const JobSystem&) = delete;

        // workerCount == 0 selects a conservative count based on hardware concurrency.
        [[nodiscard]] bool Start(std::size_t workerCount = 0);
        void Shutdown() noexcept;

        [[nodiscard]] bool IsRunning() const noexcept;
        [[nodiscard]] std::size_t PendingCount() const noexcept;
        [[nodiscard]] std::size_t WorkerCount() const noexcept;

        template<class Function, class... Args>
        auto Submit(Function&& function, Args&&... args)
            -> std::future<std::invoke_result_t<Function, Args...>>
        {
            using Result = std::invoke_result_t<Function, Args...>;
            auto task = std::make_shared<std::packaged_task<Result()>>(
                [fn = std::forward<Function>(function),
                 ... captured = std::forward<Args>(args)]() mutable -> Result
                 {
                     return std::invoke(std::move(fn), std::move(captured)...);
                 });

            auto result = task->get_future();
            {
                std::scoped_lock lock(m_mutex);
                if (!m_accepting)
                    throw std::logic_error("JobSystem is not accepting jobs");
                m_jobs.emplace([task] { (*task)(); });
            }
            m_condition.notify_one();
            return result;
        }

    private:
        void WorkerLoop() noexcept;

        mutable std::mutex m_mutex;
        std::condition_variable m_condition;
        std::queue<std::function<void()>> m_jobs;
        std::vector<std::thread> m_workers;
        bool m_accepting = false;
        bool m_stopping = false;
    };
}
