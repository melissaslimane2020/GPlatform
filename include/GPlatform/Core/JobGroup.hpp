#pragma once

#include "GPlatform/Core/JobSystem.hpp"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <stop_token>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    class JobCancelled final : public std::runtime_error
    {
    public:
        JobCancelled() : std::runtime_error("Job was cancelled before execution.") {}
    };

    struct JobGroupSnapshot
    {
        std::size_t submitted = 0;
        std::size_t succeeded = 0;
        std::size_t failed = 0;
        std::size_t cancelled = 0;
        std::size_t submissionFailures = 0;
        std::size_t outstanding = 0;
        bool accepting = false;
        bool stopRequested = false;
        bool completed = false;
    };

    struct JobBatchSubmission
    {
        std::vector<std::future<void>> jobs;
        std::exception_ptr submissionError;

        [[nodiscard]] bool FullySubmitted() const noexcept
        {
            return submissionError == nullptr;
        }
    };

    // A JobGroup is an independently managed lifetime and cancellation scope
    // over jobs submitted to an existing JobSystem. Tasks accepting std::stop_token
    // can cooperate with cancellation; tasks without it are skipped if cancellation
    // was requested before they begin.
    class JobGroup final
    {
    public:
        explicit JobGroup(JobSystem& jobs)
            : m_jobs(jobs), m_state(std::make_shared<State>())
        {
        }

        ~JobGroup()
        {
            Cancel();
        }

        JobGroup(const JobGroup&) = delete;
        JobGroup& operator=(const JobGroup&) = delete;
        JobGroup(JobGroup&&) = delete;
        JobGroup& operator=(JobGroup&&) = delete;

        template<class Function, class... Args>
        auto Submit(Function&& function, Args&&... args)
        {
            return Submit(JobPriority::Normal, std::forward<Function>(function),
                std::forward<Args>(args)...);
        }

        template<class Function, class... Args>
        auto Submit(JobPriority priority, Function&& function, Args&&... args)
        {
            using Fn = std::decay_t<Function>;
            using ArgsTuple = std::tuple<std::decay_t<Args>...>;
            auto state = m_state;
            {
                std::scoped_lock lock(state->mutex);
                if (!state->accepting)
                    throw std::logic_error("JobGroup is closed and no longer accepts jobs.");
                if (!m_jobs.IsRunning())
                    throw std::logic_error("JobGroup requires a running JobSystem.");
                ++state->submitted;
                ++state->outstanding;
            }

            auto wrapped = [state, fn = Fn(std::forward<Function>(function)),
                captured = ArgsTuple(std::forward<Args>(args)...)]() mutable
                -> decltype(auto)
            {
                try
                {
                    const auto token = state->stopSource.get_token();
                    if (token.stop_requested())
                        throw JobCancelled{};

                    if constexpr (std::is_invocable_v<Fn&, std::stop_token,
                        std::decay_t<Args>&...>)
                    {
                        if constexpr (std::is_void_v<std::invoke_result_t<Fn&,
                            std::stop_token, std::decay_t<Args>&...>>)
                        {
                            std::apply([&](auto&... values)
                                { std::invoke(fn, token, std::move(values)...); }, captured);
                            Complete(state, token.stop_requested() ? Completion::Cancelled : Completion::Succeeded);
                            return;
                        }
                        else
                        {
                            auto result = std::apply([&](auto&... values)
                                { return std::invoke(fn, token, values...); }, captured);
                            Complete(state, token.stop_requested() ? Completion::Cancelled : Completion::Succeeded);
                            return result;
                        }
                    }
                    else
                    {
                        static_assert(std::is_invocable_v<Fn&, std::decay_t<Args>&...>,
                            "JobGroup tasks must be invocable with their arguments, optionally preceded by std::stop_token.");
                        if constexpr (std::is_void_v<std::invoke_result_t<Fn&,
                            std::decay_t<Args>&...>>)
                        {
                            std::apply([&](auto&... values)
                                { std::invoke(fn, std::move(values)...); }, captured);
                            Complete(state, token.stop_requested() ? Completion::Cancelled : Completion::Succeeded);
                            return;
                        }
                        else
                        {
                            auto result = std::apply([&](auto&... values)
                                { return std::invoke(fn, values...); }, captured);
                            Complete(state, token.stop_requested() ? Completion::Cancelled : Completion::Succeeded);
                            return result;
                        }
                    }
                }
                catch (const JobCancelled&)
                {
                    Complete(state, Completion::Cancelled);
                    throw;
                }
                catch (...)
                {
                    Complete(state, Completion::Failed);
                    throw;
                }
            };

            try
            {
                return m_jobs.Submit(priority, std::forward<decltype(wrapped)>(wrapped));
            }
            catch (...)
            {
                std::scoped_lock lock(state->mutex);
                --state->submitted;
                --state->outstanding;
                ++state->submissionFailures;
                state->condition.notify_all();
                throw;
            }
        }

        [[nodiscard]] JobBatchSubmission SubmitBatch(
            std::vector<std::function<void(std::stop_token)>> tasks,
            JobPriority priority = JobPriority::Normal)
        {
            JobBatchSubmission batch;
            batch.jobs.reserve(tasks.size());
            for (auto& task : tasks)
            {
                try
                {
                    batch.jobs.push_back(Submit(priority,
                        [task = std::move(task)](std::stop_token token) mutable
                        {
                            task(token);
                        }));
                }
                catch (...)
                {
                    batch.submissionError = std::current_exception();
                    break;
                }
            }
            return batch;
        }

        [[nodiscard]] bool Close() noexcept
        {
            const auto state = m_state;
            std::scoped_lock lock(state->mutex);
            if (!state->accepting) return false;
            state->accepting = false;
            if (state->outstanding == 0) state->completed = true;
            state->condition.notify_all();
            return true;
        }

        [[nodiscard]] bool Cancel() noexcept
        {
            const auto state = m_state;
            bool changed = false;
            bool requestStop = false;
            {
                std::scoped_lock lock(state->mutex);
                if (state->accepting)
                {
                    state->accepting = false;
                    changed = true;
                }
                if (!state->stopSource.stop_requested())
                {
                    requestStop = true;
                    changed = true;
                }
                if (state->outstanding == 0) state->completed = true;
            }
            // stop callbacks are user code; never invoke them while holding the
            // group mutex, otherwise a callback querying Snapshot() can deadlock.
            if (requestStop) state->stopSource.request_stop();
            state->condition.notify_all();
            return changed;
        }

        void Wait() const
        {
            const auto state = m_state;
            std::unique_lock lock(state->mutex);
            state->condition.wait(lock, [&] { return state->outstanding == 0; });
        }

        template<class Rep, class Period>
        [[nodiscard]] bool WaitFor(
            const std::chrono::duration<Rep, Period>& timeout) const
        {
            const auto state = m_state;
            std::unique_lock lock(state->mutex);
            return state->condition.wait_for(lock, timeout,
                [&] { return state->outstanding == 0; });
        }

        void CloseAndWait()
        {
            (void)Close();
            Wait();
        }

        [[nodiscard]] JobGroupSnapshot Snapshot() const noexcept
        {
            const auto state = m_state;
            std::scoped_lock lock(state->mutex);
            return JobGroupSnapshot{
                state->submitted, state->succeeded, state->failed,
                state->cancelled, state->submissionFailures, state->outstanding,
                state->accepting, state->stopSource.stop_requested(),
                state->completed || (!state->accepting && state->outstanding == 0)};
        }

        [[nodiscard]] std::size_t OutstandingCount() const noexcept
        {
            const auto state = m_state;
            std::scoped_lock lock(state->mutex);
            return state->outstanding;
        }

    private:
        enum class Completion { Succeeded, Failed, Cancelled };

        struct State
        {
            std::mutex mutex;
            std::condition_variable condition;
            std::stop_source stopSource;
            std::size_t submitted = 0;
            std::size_t succeeded = 0;
            std::size_t failed = 0;
            std::size_t cancelled = 0;
            std::size_t submissionFailures = 0;
            std::size_t outstanding = 0;
            bool accepting = true;
            bool completed = false;
        };

        static void Complete(const std::shared_ptr<State>& state,
            const Completion completion) noexcept
        {
            {
                std::scoped_lock lock(state->mutex);
                switch (completion)
                {
                case Completion::Succeeded: ++state->succeeded; break;
                case Completion::Failed: ++state->failed; break;
                case Completion::Cancelled: ++state->cancelled; break;
                }
                if (state->outstanding > 0) --state->outstanding;
                if (!state->accepting && state->outstanding == 0)
                    state->completed = true;
            }
            state->condition.notify_all();
        }

        JobSystem& m_jobs;
        std::shared_ptr<State> m_state;
    };
}
