#pragma once

#include "GPlatform/Scene/SceneCommandProcessor.hpp"
#include "GPlatform/Scene/CommandPermissionSystem.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    using ScheduledCommandId = std::uint64_t;

    enum class ScheduledCommandState : std::uint8_t
    {
        Pending, Paused, Executing, Completed, Failed, Cancelled
    };

    struct ScheduledCommandSnapshot
    {
        ScheduledCommandId id = 0;
        std::chrono::steady_clock::time_point dueTime{};
        std::chrono::steady_clock::duration interval{};
        ScheduledCommandState state = ScheduledCommandState::Pending;
        std::uint64_t executionCount = 0;
        std::wstring lastSummary;
        std::wstring lastError;
    };

    // Owner-thread dispatcher for timed scene commands. Scheduling/cancellation may
    // be requested from other threads; Pump executes due work on its caller thread.
    // Scene references supplied to ScheduleSceneCommandAt must outlive the job.
    class SceneCommandScheduler final
    {
    public:
        using Clock = std::chrono::steady_clock;
        using TimePoint = Clock::time_point;
        using Duration = Clock::duration;
        using Callback = std::function<SceneCommandReport()>;

        [[nodiscard]] ScheduledCommandId ScheduleAt(
            TimePoint dueTime, Callback callback, Duration repeatInterval = Duration::zero())
        {
            if (!callback) throw std::invalid_argument("A scheduled command requires an execution callback.");
            if (repeatInterval < Duration::zero())
                throw std::invalid_argument("A repeat interval cannot be negative.");

            std::lock_guard lock(m_mutex);
            if (m_nextId == 0 || m_nextId == (std::numeric_limits<ScheduledCommandId>::max)())
                throw std::overflow_error("Scheduled command ID space exhausted.");
            auto job = std::make_shared<Job>();
            job->snapshot.id = m_nextId++;
            job->snapshot.dueTime = dueTime;
            job->snapshot.interval = repeatInterval;
            job->callback = std::move(callback);
            m_jobs.push_back(job);
            return job->snapshot.id;
        }

        template<class Rep, class Period>
        [[nodiscard]] ScheduledCommandId ScheduleAfter(
            std::chrono::duration<Rep, Period> delay, Callback callback,
            Duration repeatInterval = Duration::zero())
        {
            if (delay < delay.zero())
                throw std::invalid_argument("A scheduled delay cannot be negative.");
            return ScheduleAt(Clock::now() + std::chrono::duration_cast<Duration>(delay),
                std::move(callback), repeatInterval);
        }

        [[nodiscard]] ScheduledCommandId ScheduleAtWallClock(
            std::chrono::system_clock::time_point dueTime, Callback callback,
            Duration repeatInterval = Duration::zero())
        {
            const auto wallNow = std::chrono::system_clock::now();
            const auto steadyNow = Clock::now();
            const auto delta = dueTime > wallNow ? dueTime - wallNow : std::chrono::system_clock::duration::zero();
            return ScheduleAt(steadyNow + std::chrono::duration_cast<Duration>(delta),
                std::move(callback), repeatInterval);
        }

        [[nodiscard]] ScheduledCommandId ScheduleSceneCommandAtWallClock(
            std::chrono::system_clock::time_point dueTime, std::wstring instructions,
            Scene& scene, EntityId selectedEntity, Duration repeatInterval = Duration::zero())
        {
            return ScheduleAtWallClock(dueTime,
                [&scene, instructions = std::move(instructions), selectedEntity]() {
                    return SceneCommandProcessor::Apply(instructions, scene, selectedEntity);
                }, repeatInterval);
        }

        [[nodiscard]] ScheduledCommandId ScheduleSceneCommandAt(
            TimePoint dueTime, std::wstring instructions, Scene& scene,
            EntityId selectedEntity, Duration repeatInterval = Duration::zero())
        {
            return ScheduleAt(dueTime,
                [&scene, instructions = std::move(instructions), selectedEntity]() {
                    return SceneCommandProcessor::Apply(instructions, scene, selectedEntity);
                }, repeatInterval);
        }

        // The provider is called at dispatch time, not schedule-creation time.
        // It must resolve the current authenticated principal and current grants
        // from the application's trusted session/authorization service.
        using PermissionContextProvider =
            std::function<std::optional<CommandPermissionContext>()>;

        [[nodiscard]] ScheduledCommandId ScheduleAuthorizedSceneCommandAt(
            TimePoint dueTime, std::wstring instructions, Scene& scene,
            EntityId selectedEntity, PermissionContextProvider permissionProvider,
            Duration repeatInterval = Duration::zero())
        {
            if (!permissionProvider)
                throw std::invalid_argument("An authorized scheduled command requires a permission-context provider.");

            return ScheduleAt(dueTime,
                [&scene, instructions = std::move(instructions), selectedEntity,
                    permissionProvider = std::move(permissionProvider)]() mutable {
                    const auto permission = permissionProvider();
                    if (!permission)
                    {
                        SceneCommandReport report;
                        report.rejectedCommands = 1;
                        report.summary =
                            L"Scheduled command denied: current authenticated permission context is unavailable.";
                        return report;
                    }
                    return SceneCommandProcessor::ApplyAuthorized(
                        instructions, scene, selectedEntity, *permission);
                }, repeatInterval);
        }

        template<class Rep, class Period>
        [[nodiscard]] ScheduledCommandId ScheduleSceneCommandAfter(
            std::chrono::duration<Rep, Period> delay, std::wstring instructions,
            Scene& scene, EntityId selectedEntity, Duration repeatInterval = Duration::zero())
        {
            if (delay < delay.zero())
                throw std::invalid_argument("A scheduled delay cannot be negative.");
            return ScheduleSceneCommandAt(Clock::now() +
                std::chrono::duration_cast<Duration>(delay), std::move(instructions),
                scene, selectedEntity, repeatInterval);
        }

        [[nodiscard]] bool Cancel(ScheduledCommandId id)
        {
            std::lock_guard lock(m_mutex);
            const auto job = FindJob(id);
            if (!job || IsTerminal(job->snapshot.state)) return false;
            if (job->snapshot.state == ScheduledCommandState::Executing)
                job->cancelRequested = true;
            else
                job->snapshot.state = ScheduledCommandState::Cancelled;
            return true;
        }

        [[nodiscard]] bool Pause(ScheduledCommandId id, TimePoint now = Clock::now())
        {
            std::lock_guard lock(m_mutex);
            const auto job = FindJob(id);
            if (!job || job->snapshot.state != ScheduledCommandState::Pending) return false;
            job->remaining = job->snapshot.dueTime > now
                ? job->snapshot.dueTime - now : Duration::zero();
            job->snapshot.state = ScheduledCommandState::Paused;
            return true;
        }

        [[nodiscard]] bool Resume(ScheduledCommandId id, TimePoint now = Clock::now())
        {
            std::lock_guard lock(m_mutex);
            const auto job = FindJob(id);
            if (!job || job->snapshot.state != ScheduledCommandState::Paused) return false;
            job->snapshot.dueTime = now + job->remaining;
            job->snapshot.state = ScheduledCommandState::Pending;
            return true;
        }

        [[nodiscard]] bool Reschedule(ScheduledCommandId id, TimePoint dueTime)
        {
            std::lock_guard lock(m_mutex);
            const auto job = FindJob(id);
            if (!job || (job->snapshot.state != ScheduledCommandState::Pending &&
                job->snapshot.state != ScheduledCommandState::Paused)) return false;
            job->snapshot.dueTime = dueTime;
            job->remaining = Duration::zero();
            job->snapshot.state = ScheduledCommandState::Pending;
            return true;
        }

        // Executes each due job at most once per pump. Repeating jobs skip missed
        // intervals rather than producing an unbounded catch-up burst.
        [[nodiscard]] std::size_t Pump(TimePoint now = Clock::now())
        {
            std::vector<std::shared_ptr<Job>> due;
            {
                std::lock_guard lock(m_mutex);
                for (const auto& job : m_jobs)
                {
                    if (job->snapshot.state == ScheduledCommandState::Pending &&
                        job->snapshot.dueTime <= now)
                    {
                        job->snapshot.state = ScheduledCommandState::Executing;
                        due.push_back(job);
                    }
                }
            }

            std::size_t executed = 0;
            for (const auto& job : due)
            {
                SceneCommandReport report{};
                std::wstring failure;
                try
                {
                    report = job->callback();
                    if (report.rejectedCommands != 0 || report.appliedCommands == 0)
                        failure = report.summary.empty()
                            ? L"Scheduled command was rejected by the scene command processor."
                            : report.summary;
                }
                catch (const std::exception& error)
                {
                    failure.assign(error.what(), error.what() + std::char_traits<char>::length(error.what()));
                }
                catch (...)
                {
                    failure = L"Scheduled command failed with an unknown exception.";
                }

                {
                    std::lock_guard lock(m_mutex);
                    ++job->snapshot.executionCount;
                    job->snapshot.lastSummary = report.summary;
                    job->snapshot.lastError = failure;
                    if (job->cancelRequested)
                        job->snapshot.state = ScheduledCommandState::Cancelled;
                    else if (!failure.empty())
                        job->snapshot.state = ScheduledCommandState::Failed;
                    else if (job->snapshot.interval > Duration::zero())
                    {
                        TimePoint next = job->snapshot.dueTime + job->snapshot.interval;
                        if (next <= now) { const auto missed = (now - next) / job->snapshot.interval + 1; next += job->snapshot.interval * missed; }
                        job->snapshot.dueTime = next;
                        job->snapshot.state = ScheduledCommandState::Pending;
                    }
                    else
                        job->snapshot.state = ScheduledCommandState::Completed;
                }
                ++executed;
            }
            return executed;
        }

        [[nodiscard]] bool Get(ScheduledCommandId id, ScheduledCommandSnapshot& result) const
        {
            std::lock_guard lock(m_mutex);
            const auto job = FindJob(id);
            if (!job) return false;
            result = job->snapshot;
            return true;
        }

        [[nodiscard]] std::vector<ScheduledCommandSnapshot> Snapshot() const
        {
            std::lock_guard lock(m_mutex);
            std::vector<ScheduledCommandSnapshot> result;
            result.reserve(m_jobs.size());
            for (const auto& job : m_jobs) result.push_back(job->snapshot);
            return result;
        }

        std::size_t CancelAll()
        {
            std::lock_guard lock(m_mutex);
            std::size_t cancelled = 0;
            for (const auto& job : m_jobs)
            {
                if (IsTerminal(job->snapshot.state)) continue;
                if (job->snapshot.state == ScheduledCommandState::Executing)
                    job->cancelRequested = true;
                else
                    job->snapshot.state = ScheduledCommandState::Cancelled;
                ++cancelled;
            }
            return cancelled;
        }

        std::size_t PruneTerminal()
        {
            std::lock_guard lock(m_mutex);
            const auto oldSize = m_jobs.size();
            std::erase_if(m_jobs, [](const auto& job) { return IsTerminal(job->snapshot.state); });
            return oldSize - m_jobs.size();
        }

    private:
        struct Job
        {
            ScheduledCommandSnapshot snapshot;
            Callback callback;
            Duration remaining{};
            bool cancelRequested = false;
        };

        [[nodiscard]] std::shared_ptr<Job> FindJob(ScheduledCommandId id) const
        {
            const auto found = std::find_if(m_jobs.begin(), m_jobs.end(),
                [id](const auto& job) { return job->snapshot.id == id; });
            return found == m_jobs.end() ? nullptr : *found;
        }

        [[nodiscard]] static bool IsTerminal(ScheduledCommandState state) noexcept
        {
            return state == ScheduledCommandState::Completed ||
                state == ScheduledCommandState::Failed ||
                state == ScheduledCommandState::Cancelled;
        }

        mutable std::mutex m_mutex;
        std::vector<std::shared_ptr<Job>> m_jobs;
        ScheduledCommandId m_nextId = 1;
    };
}
