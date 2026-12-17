#include "GPlatform/Runtime/FrameExecutionPipeline.hpp"

#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    void Require(bool condition)
    {
        if (!condition) std::abort();
    }
}

int main()
{
    using namespace GPlatform;

    Scene::World world;
    Scene::SystemScheduler scheduler;
    Input::InputSystem input;
    Runtime::FrameExecutionPipeline pipeline({1.0 / 60.0, 0.25, 8});

    std::vector<int> order;
    std::size_t simulationSteps = 0;
    (void)scheduler.RegisterSystem("frame-simulation", 0,
        [&](Scene::World&, float delta)
        {
            Require(delta > 0.0f);
            ++simulationSteps;
            order.push_back(3);
        });

    const auto first = pipeline.Execute(1.0 / 30.0, world, scheduler, input,
        [&](Input::InputSystem& activeInput)
        {
            Require(activeInput.GetActiveContext() == Input::InputContext::Game);
            order.push_back(1);
            return true;
        },
        [&](double delta)
        {
            Require(delta > 0.0 && delta <= 0.25);
            order.push_back(2);
        },
        [&](double alpha)
        {
            Require(alpha >= 0.0 && alpha <= 1.0);
            order.push_back(4);
        });

    Require(first.completed);
    Require(first.frameIndex == 1);
    Require(first.timing.fixedSteps == 2);
    Require(simulationSteps == 2);
    Require((order == std::vector<int>{1, 2, 3, 3, 4}));
    Require(pipeline.GetFrameCount() == 1);
    Require(pipeline.GetCurrentPhase() == Runtime::FramePhase::Complete);
    Require(!pipeline.IsExecuting());

    const auto traceSnapshot = pipeline.TraceRecorder().Snapshot();
    Require(traceSnapshot.size() == 5);
    const GPlatform::Diagnostics::Span* frameSpan = nullptr;
    const GPlatform::Diagnostics::Span* inputSpan = nullptr;
    const GPlatform::Diagnostics::Span* updateSpan = nullptr;
    const GPlatform::Diagnostics::Span* simulationSpan = nullptr;
    const GPlatform::Diagnostics::Span* renderSpan = nullptr;
    for (const auto& span : traceSnapshot)
    {
        Require(span.IsEnded());
        Require(span.end >= span.start);
        if (span.name == "Runtime.Frame") frameSpan = &span;
        else if (span.name == "Runtime.Input") inputSpan = &span;
        else if (span.name == "Runtime.Update") updateSpan = &span;
        else if (span.name == "Runtime.Simulation") simulationSpan = &span;
        else if (span.name == "Runtime.Render") renderSpan = &span;
    }
    Require(frameSpan && inputSpan && updateSpan && simulationSpan && renderSpan);
    Require(inputSpan->context.traceId.value == frameSpan->context.traceId.value);
    Require(updateSpan->context.traceId.value == frameSpan->context.traceId.value);
    Require(simulationSpan->context.traceId.value == frameSpan->context.traceId.value);
    Require(renderSpan->context.traceId.value == frameSpan->context.traceId.value);
    Require(inputSpan->context.parentSpanId == frameSpan->context.spanId);
    Require(updateSpan->context.parentSpanId == frameSpan->context.spanId);
    Require(simulationSpan->context.parentSpanId == frameSpan->context.spanId);
    Require(renderSpan->context.parentSpanId == simulationSpan->context.spanId);

    // Input cancellation prevents update, simulation and rendering.
    order.clear();
    const auto cancelled = pipeline.Execute(1.0 / 60.0, world, scheduler, input,
        [&](Input::InputSystem&) { order.push_back(1); return false; },
        [&](double) { order.push_back(2); },
        [&](double) { order.push_back(4); });
    Require(!cancelled.completed);
    Require(cancelled.frameIndex == 1);
    Require(!cancelled.error.empty());
    Require((order == std::vector<int>{1}));
    Require(pipeline.GetFrameCount() == 1);

    // Update failures are attributed to the exact phase and do not poison
    // the pipeline's reentrancy guard or prevent a later frame from executing.
    const auto failed = pipeline.Execute(1.0 / 60.0, world, scheduler, input,
        [](Input::InputSystem&) { return true; },
        [](double) { throw std::runtime_error("update failure"); },
        [](double) {});
    Require(!failed.completed);
    Require(failed.failedPhase == Runtime::FramePhase::Update);
    Require(failed.error == "update failure");
    Require(!pipeline.IsExecuting());

    order.clear();
    const auto recovered = pipeline.Execute(1.0 / 60.0, world, scheduler, input,
        [&](Input::InputSystem&) { order.push_back(1); return true; },
        [&](double) { order.push_back(2); },
        [&](double) { order.push_back(4); });
    Require(recovered.completed);
    Require(recovered.frameIndex == 2);
    Require((order.front() == 1 && order.back() == 4));
    Require(pipeline.GetFrameCount() == 2);

    // A large stall is bounded by the configured maximum and reports discarded time.
    const auto stalled = pipeline.Execute(1.0, world, scheduler, input,
        [](Input::InputSystem&) { return true; },
        [](double delta) { Require(delta == 0.25); },
        [](double) {});
    Require(stalled.completed);
    Require(stalled.timing.droppedSeconds >= 0.75);
    Require(stalled.timing.fixedSteps <= 8);

    pipeline.Reset();
    Require(pipeline.GetFrameCount() == 0);
    Require(pipeline.GetAccumulatorSeconds() == 0.0);
    Require(pipeline.GetCurrentPhase() == Runtime::FramePhase::Idle);
    return EXIT_SUCCESS;
}
