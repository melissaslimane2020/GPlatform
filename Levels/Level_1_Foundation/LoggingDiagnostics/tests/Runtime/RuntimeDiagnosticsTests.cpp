#include "GPlatform/Runtime/RuntimeDiagnostics.hpp"
#include "GPlatform/Runtime/FrameExecutionPipeline.hpp"

#include <cstdlib>
#include <stdexcept>

namespace { void Require(bool value) { if (!value) std::abort(); } }

int main()
{
    using namespace GPlatform;
    Runtime::RuntimeDiagnostics diagnostics(4);
    diagnostics.RecordPhase("Update", 2.0);
    diagnostics.RecordPhase("Update", 4.0);
    diagnostics.RecordFrame(10.0, 1);
    diagnostics.RecordFrame(20.0, 2);
    diagnostics.SetFrameWarningThreshold(15.0);
    diagnostics.RecordFrame(30.0, 3);
    diagnostics.RecordSystemHealth("Audio", false, "device initialization failed", 3);

    const auto snapshot = diagnostics.Snapshot();
    Require(snapshot.frameCount == 3);
    Require(snapshot.lastFrameMilliseconds == 30.0);
    Require(snapshot.averageFrameMilliseconds == 20.0);
    Require(snapshot.framesPerSecond > 0.0);
    Require(snapshot.p95FrameMilliseconds == 30.0);
    Require(snapshot.phases.size() == 1);
    Require(snapshot.phases[0].phase == "Update");
    Require(snapshot.phases[0].sampleCount == 2);
    Require(snapshot.phases[0].averageMilliseconds == 3.0);
    Require(snapshot.alerts.size() == 2);
    Require(snapshot.systems.size() == 1);
    Require(snapshot.systems[0].system == "Audio" && !snapshot.systems[0].healthy);
    Require(snapshot.resources.gpuAvailable == false);

    Scene::World world;
    Scene::SystemScheduler scheduler;
    Input::InputSystem input;
    Runtime::FrameExecutionPipeline pipeline;
    const auto frame = pipeline.Execute(1.0 / 60.0, world, scheduler, input,
        [](Input::InputSystem&) { return true; },
        [](double) {},
        [](double) {});
    Require(frame.completed);
    const auto live = pipeline.Diagnostics().Snapshot();
    Require(live.frameCount == 1);
    Require(live.lastFrameMilliseconds >= 0.0);
    Require(!live.phases.empty());

    diagnostics.Clear();
    Require(diagnostics.Snapshot().frameCount == 0);
    return EXIT_SUCCESS;
}
