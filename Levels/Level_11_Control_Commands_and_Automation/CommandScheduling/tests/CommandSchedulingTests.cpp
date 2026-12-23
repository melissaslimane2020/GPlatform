#include "GPlatform/Scene/SceneCommandScheduler.hpp"

#include <cassert>
#include <chrono>
#include <stdexcept>
#include <string>

using namespace GPlatform::Scene;

int main()
{
    using Clock = SceneCommandScheduler::Clock;
    using Duration = SceneCommandScheduler::Duration;
    const auto origin = Clock::time_point{};

    // A command cannot execute before its deadline and executes exactly once after it.
    {
        SceneCommandScheduler scheduler;
        int calls = 0;
        const auto id = scheduler.ScheduleAt(origin + std::chrono::seconds(5), [&]() {
            ++calls;
            SceneCommandReport report;
            report.appliedCommands = 1;
            report.summary = L"applied";
            return report;
        });
        assert(scheduler.Pump(origin + std::chrono::seconds(4)) == 0);
        assert(calls == 0);
        assert(scheduler.Pump(origin + std::chrono::seconds(5)) == 1);
        assert(calls == 1);
        ScheduledCommandSnapshot snapshot;
        assert(scheduler.Get(id, snapshot));
        assert(snapshot.state == ScheduledCommandState::Completed);
        assert(snapshot.executionCount == 1);
        assert(scheduler.Pump(origin + std::chrono::hours(1)) == 0);
    }

    // Pause preserves remaining delay; resume and reschedule change the actual deadline.
    {
        SceneCommandScheduler scheduler;
        int calls = 0;
        const auto id = scheduler.ScheduleAt(origin + std::chrono::seconds(10), [&]() {
            ++calls;
            SceneCommandReport report;
            report.appliedCommands = 1;
            return report;
        });
        assert(scheduler.Pause(id, origin + std::chrono::seconds(4)));
        assert(!scheduler.Pump(origin + std::chrono::seconds(30)));
        assert(scheduler.Resume(id, origin + std::chrono::seconds(30)));
        assert(scheduler.Pump(origin + std::chrono::seconds(35)) == 0);
        assert(scheduler.Pump(origin + std::chrono::seconds(36)) == 1);
        assert(calls == 1);
    }

    // Rescheduling replaces a pending deadline instead of creating a duplicate job.
    {
        SceneCommandScheduler scheduler;
        int calls = 0;
        const auto id = scheduler.ScheduleAt(origin + std::chrono::seconds(2), [&]() {
            ++calls;
            SceneCommandReport report;
            report.appliedCommands = 1;
            return report;
        });
        assert(scheduler.Reschedule(id, origin + std::chrono::seconds(8)));
        assert(scheduler.Pump(origin + std::chrono::seconds(7)) == 0);
        assert(scheduler.Pump(origin + std::chrono::seconds(8)) == 1);
        assert(calls == 1);
    }

    // Absolute wall-clock dates are converted to monotonic deadlines.
    {
        SceneCommandScheduler scheduler;
        int calls = 0;
        const auto id = scheduler.ScheduleAtWallClock(
            std::chrono::system_clock::now() - std::chrono::seconds(1), [&]() {
                ++calls;
                SceneCommandReport report;
                report.appliedCommands = 1;
                return report;
            });
        assert(scheduler.Pump() == 1);
        assert(calls == 1);
        ScheduledCommandSnapshot snapshot;
        assert(scheduler.Get(id, snapshot));
        assert(snapshot.state == ScheduledCommandState::Completed);
    }

    // Repeating work runs once per pump, skips missed intervals, and can be cancelled.
    {
        SceneCommandScheduler scheduler;
        int calls = 0;
        const auto id = scheduler.ScheduleAt(origin + std::chrono::seconds(2), [&]() {
            ++calls;
            SceneCommandReport report;
            report.appliedCommands = 1;
            return report;
        }, std::chrono::seconds(3));
        assert(scheduler.Pump(origin + std::chrono::seconds(20)) == 1);
        assert(calls == 1);
        ScheduledCommandSnapshot snapshot;
        assert(scheduler.Get(id, snapshot));
        assert(snapshot.state == ScheduledCommandState::Pending);
        assert(snapshot.dueTime == origin + std::chrono::seconds(23));
        assert(scheduler.Pump(origin + std::chrono::seconds(23)) == 1);
        assert(calls == 2);
        assert(scheduler.Cancel(id));
        assert(scheduler.Pump(origin + std::chrono::hours(2)) == 0);
        assert(calls == 2);
    }

    // A real scheduled scene command is dispatched through SceneCommandProcessor.
    {
        SceneCommandScheduler scheduler;
        Scene scene;
        const auto id = scheduler.ScheduleSceneCommandAt(
            origin + std::chrono::seconds(1),
            L"create entity name=ScheduledSoldier", scene, 0);
        assert(scene.world.EntityCount() == 0);
        assert(scheduler.Pump(origin) == 0);
        assert(scheduler.Pump(origin + std::chrono::seconds(1)) == 1);
        assert(scene.world.EntityCount() == 1);
        assert(scene.world.GetEntities().front().name == "ScheduledSoldier");
        assert(scene.dirty);
        ScheduledCommandSnapshot snapshot;
        assert(scheduler.Get(id, snapshot));
        assert(snapshot.state == ScheduledCommandState::Completed);
        assert(snapshot.lastError.empty());
    }

    // Authorized scheduled commands resolve current permissions only when due.
    {
        SceneCommandScheduler scheduler;
        Scene scene;
        CommandRole currentRole = CommandRole::Builder;
        int permissionLookups = 0;
        const auto id = scheduler.ScheduleAuthorizedSceneCommandAt(
            origin + std::chrono::seconds(3),
            L"create entity name=PermissionCheckedLater", scene, 0,
            [&]() -> std::optional<CommandPermissionContext> {
                ++permissionLookups;
                CommandPermissionContext context;
                context.subjectId = "session.current-user";
                context.role = currentRole;
                return context;
            });

        assert(permissionLookups == 0);
        assert(scheduler.Pump(origin + std::chrono::seconds(2)) == 0);
        assert(permissionLookups == 0);

        // The creator's permission is revoked after scheduling but before dispatch.
        currentRole = CommandRole::Viewer;
        assert(scheduler.Pump(origin + std::chrono::seconds(3)) == 1);
        assert(permissionLookups == 1);
        assert(scene.world.EntityCount() == 0);

        ScheduledCommandSnapshot snapshot;
        assert(scheduler.Get(id, snapshot));
        assert(snapshot.state == ScheduledCommandState::Failed);
        assert(snapshot.lastError.find(L"denied") != std::wstring::npos);
    }

    // A currently authorized principal is allowed through the normal command processor.
    {
        SceneCommandScheduler scheduler;
        Scene scene;
        const auto id = scheduler.ScheduleAuthorizedSceneCommandAt(
            origin, L"create entity name=CurrentlyAuthorized", scene, 0,
            []() -> std::optional<CommandPermissionContext> {
                CommandPermissionContext context;
                context.subjectId = "session.builder";
                context.role = CommandRole::Builder;
                return context;
            });
        assert(scheduler.Pump(origin) == 1);
        assert(scene.world.EntityCount() == 1);
        assert(scene.world.GetEntities().front().name == "CurrentlyAuthorized");
        ScheduledCommandSnapshot snapshot;
        assert(scheduler.Get(id, snapshot));
        assert(snapshot.state == ScheduledCommandState::Completed);
    }

    // An unavailable current identity fails closed and is never treated as execution.
    {
        SceneCommandScheduler scheduler;
        Scene scene;
        int permissionLookups = 0;
        const auto id = scheduler.ScheduleAuthorizedSceneCommandAt(
            origin, L"create entity name=MustNotRun", scene, 0,
            [&]() -> std::optional<CommandPermissionContext> {
                ++permissionLookups;
                return std::nullopt;
            });
        assert(scheduler.Pump(origin) == 1);
        assert(permissionLookups == 1);
        assert(scene.world.EntityCount() == 0);
        ScheduledCommandSnapshot snapshot;
        assert(scheduler.Get(id, snapshot));
        assert(snapshot.state == ScheduledCommandState::Failed);
    }

    // Rejected commands and thrown callbacks are surfaced as failed jobs.
    {
        SceneCommandScheduler scheduler;
        const auto rejected = scheduler.ScheduleAt(origin, []() {
            SceneCommandReport report;
            report.rejectedCommands = 1;
            report.summary = L"rejected";
            return report;
        });
        const auto throwing = scheduler.ScheduleAt(origin, []() -> SceneCommandReport {
            throw std::runtime_error("callback failure");
        });
        assert(scheduler.Pump(origin) == 2);
        ScheduledCommandSnapshot snapshot;
        assert(scheduler.Get(rejected, snapshot));
        assert(snapshot.state == ScheduledCommandState::Failed);
        assert(snapshot.lastError == L"rejected");
        assert(scheduler.Get(throwing, snapshot));
        assert(snapshot.state == ScheduledCommandState::Failed);
        assert(snapshot.lastError.find(L"callback failure") != std::wstring::npos);
        assert(scheduler.PruneTerminal() == 2);
        assert(scheduler.Snapshot().empty());
    }

    // Cancellation and invalid timing inputs are handled explicitly.
    {
        SceneCommandScheduler scheduler;
        const auto id = scheduler.ScheduleAt(origin, []() {
            SceneCommandReport report;
            report.appliedCommands = 1;
            return report;
        });
        assert(scheduler.Cancel(id));
        assert(!scheduler.Cancel(id));
        bool threw = false;
        try { (void)scheduler.ScheduleAt(origin, [] { return SceneCommandReport{}; }, -Duration{1}); }
        catch (const std::invalid_argument&) { threw = true; }
        assert(threw);
    }

    return 0;
}
