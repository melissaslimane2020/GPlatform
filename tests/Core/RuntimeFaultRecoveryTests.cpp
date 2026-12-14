#include "GPlatform/Core/RuntimeFaultRecovery.hpp"
#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"
#include "GPlatform/Core/JobSystem.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace GPlatform::Core;

int main()
{
    int memoryStarts = 0, memoryStops = 0, workerStarts = 0, workerStops = 0;
    RuntimeFaultRecovery recovery;
    assert(recovery.RegisterSubsystem("memory", {},
        [&] { ++memoryStops; return true; },
        [&] { ++memoryStarts; return true; }));
    assert(recovery.RegisterSubsystem("workers", {"memory"},
        [&] { ++workerStops; return true; },
        [&] { ++workerStarts; return true; }));

    assert(recovery.ReportFault("memory", "allocation invariant failed"));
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
    return 0;
}
