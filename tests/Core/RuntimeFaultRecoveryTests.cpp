#include "GPlatform/Core/RuntimeFaultRecovery.hpp"
#include "GPlatform/Core/RuntimeEventOrchestrator.hpp"
#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"
#include "GPlatform/Core/JobSystem.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <utility>

using namespace GPlatform::Core;

int main()
{
    int memoryStarts = 0, memoryStops = 0, workerStarts = 0, workerStops = 0;
    RuntimeFaultRecovery recovery;
    std::size_t observedFaults = 0;
    recovery.SetFaultObserver([&](const RuntimeFaultRecord& record)
    {
        assert(record.subsystem == "memory");
        ++observedFaults;
        // The observer runs outside the recovery mutex and can safely query history.
        assert(recovery.History().size() == 1);
    });
    assert(recovery.RegisterSubsystem("memory", {},
        [&] { ++memoryStops; return true; },
        [&] { ++memoryStarts; return true; }));
    assert(recovery.RegisterSubsystem("workers", {"memory"},
        [&] { ++workerStops; return true; },
        [&] { ++workerStarts; return true; }));

    assert(recovery.ReportFault("memory", "allocation invariant failed"));
    assert(observedFaults == 1);
    assert(recovery.IsFaulted("memory") && !recovery.IsIsolated("memory"));
    assert(recovery.Recover("memory"));
    assert(memoryStops == 1 && workerStops == 1);
    assert(memoryStarts == 1 && workerStarts == 1);
    assert(!recovery.IsFaulted("memory") && !recovery.IsIsolated("memory") && !recovery.IsIsolated("workers"));
    assert(recovery.History().size() == 1 && recovery.History()[0].recovered);

    RuntimeFaultRecovery failing;
    int attempts = 0;
    assert(failing.RegisterSubsystem("renderer", {},
        [] { return true; },
        [&] { ++attempts; return false; }));
    assert(failing.ReportFault("renderer", "device removed", RuntimeFaultSeverity::Serious));
    assert(!failing.Recover("renderer", 3));
    assert(attempts == 3);
    assert(failing.IsFaulted("renderer") && failing.IsIsolated("renderer") && failing.IsSafeMode());

    JobSystem jobs;
    assert(jobs.Start(1));
    RuntimeFaultRecovery taskRecovery;
    assert(taskRecovery.RegisterSubsystem("physics-task", {},
        [] { return true; }, [] { return true; }));
    RuntimeTaskCoordinator coordinator;
    coordinator.SetFaultHandler([&](const std::string& name, const std::string& message)
    {
        assert(taskRecovery.ReportFault(name, message, RuntimeFaultSeverity::Serious));
    });
    assert(coordinator.RegisterTask("physics-task", {}, {},
        [] { throw std::runtime_error("physics integration failed"); }));
    bool taskExceptionObserved = false;
    try { (void)coordinator.Execute(jobs); }
    catch (const std::runtime_error&) { taskExceptionObserved = true; }
    assert(taskExceptionObserved && taskRecovery.IsFaulted("physics-task"));
    assert(taskRecovery.Recover("physics-task"));
    jobs.Shutdown();

    RuntimeFaultRecovery critical;
    assert(critical.RegisterSubsystem("audio", {}, [] { return true; }, [] { return true; }));
    assert(critical.ReportFault("audio", "device failure", RuntimeFaultSeverity::Critical));
    assert(critical.IsSafeMode());
    assert(!critical.RegisterSubsystem("audio", {}, [] { return true; }, [] { return true; }));

    // Runtime event orchestration serializes nested publications, preserves
    // sequence order, isolates observer exceptions and supports safe unsubscribe.
    {
        RuntimeEventOrchestrator events;
        std::vector<std::string> deliveryOrder;
        std::size_t observerFailures = 0;
        events.SetObserverFailureHandler(
            [&](const RuntimeEvent&, const std::string&) { ++observerFailures; });

        (void)events.Subscribe([&](const RuntimeEvent& event)
        {
            deliveryOrder.push_back("A" + std::to_string(event.sequence));
            if (event.sequence == 1)
            {
                RuntimeEvent nested;
                nested.kind = RuntimeEventKind::FaultReported;
                nested.state = RuntimeLifecycleState::Starting;
                nested.subsystem = "renderer";
                nested.message = "nested fault";
                assert(events.Publish(std::move(nested)));
            }
        });
        (void)events.Subscribe([&](const RuntimeEvent& event)
        {
            deliveryOrder.push_back("B" + std::to_string(event.sequence));
        });
        (void)events.Subscribe([&](const RuntimeEvent& event)
        {
            if (event.sequence == 1) throw std::runtime_error("observer failure");
        });

        RuntimeEvent startup;
        startup.kind = RuntimeEventKind::StartupBeginning;
        startup.previousState = RuntimeLifecycleState::Cold;
        startup.state = RuntimeLifecycleState::Starting;
        assert(events.Publish(std::move(startup)));
        assert((deliveryOrder == std::vector<std::string>{"A1", "B1", "A2", "B2"}));
        assert(events.LastSequence() == 2);
        assert(events.PendingCount() == 0);
        assert(events.ObserverFailureCount() == 1 && observerFailures == 1);

        int removedListenerCalls = 0;
        const auto removedToken = events.Subscribe(
            [&](const RuntimeEvent&) { ++removedListenerCalls; });
        assert(removedToken != 0 && events.Unsubscribe(removedToken));
        assert(!events.Unsubscribe(removedToken));
        RuntimeEvent shutdown;
        shutdown.kind = RuntimeEventKind::ShutdownBeginning;
        shutdown.state = RuntimeLifecycleState::Stopping;
        assert(events.Publish(std::move(shutdown)));
        assert(removedListenerCalls == 0);
        assert(events.LastSequence() == 3);
    }

    // The queue has a hard bound: recursive publishers receive a failure
    // instead of allowing an unbounded event storm to exhaust runtime memory.
    {
        RuntimeEventOrchestrator bounded(1);
        bool firstQueued = false;
        bool overflowRejected = false;
        (void)bounded.Subscribe([&](const RuntimeEvent& event)
        {
            if (event.sequence != 1) return;
            RuntimeEvent queued;
            queued.kind = RuntimeEventKind::StateChanged;
            firstQueued = bounded.Publish(std::move(queued));
            RuntimeEvent overflow;
            overflow.kind = RuntimeEventKind::SystemError;
            overflowRejected = !bounded.Publish(std::move(overflow));
        });
        RuntimeEvent initial;
        initial.kind = RuntimeEventKind::StartupBeginning;
        assert(bounded.Publish(std::move(initial)));
        assert(firstQueued && overflowRejected);
        assert(bounded.DroppedEventCount() == 1);
        assert(bounded.LastSequence() == 2);
    }

    return 0;
}
