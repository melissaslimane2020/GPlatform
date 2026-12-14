#include "GPlatform/Core/RuntimeFaultRecovery.hpp"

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

    RuntimeFaultRecovery critical;
    assert(critical.RegisterSubsystem("audio", {}, [] { return true; }, [] { return true; }));
    assert(critical.ReportFault("audio", "device failure", RuntimeFaultSeverity::Critical));
    assert(critical.IsSafeMode());
    assert(!critical.RegisterSubsystem("audio", {}, [] { return true; }, [] { return true; }));
    return 0;
}
