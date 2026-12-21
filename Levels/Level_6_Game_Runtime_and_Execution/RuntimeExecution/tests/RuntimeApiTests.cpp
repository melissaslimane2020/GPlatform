#include "GPlatform/Runtime/Internal/GameRuntime.hpp"

#include <cstdlib>
#include <iostream>

int main()
{
    using GPlatform::Runtime::GameRuntime;
    using GPlatform::Runtime::GameRuntimeState;

    GameRuntime runtime;
    if (runtime.GetState() != GameRuntimeState::Uninitialized) return EXIT_FAILURE;
    if (runtime.CanTransitionTo(GameRuntimeState::Playing)) return EXIT_FAILURE;
    if (!runtime.Initialize()) return EXIT_FAILURE;
    if (runtime.GetState() != GameRuntimeState::Ready) return EXIT_FAILURE;
    if (!runtime.Jobs().IsRunning()) return EXIT_FAILURE;
    if (!runtime.CanTransitionTo(GameRuntimeState::Playing)) return EXIT_FAILURE;
    if (runtime.GetStateTransitionCount() != 2) return EXIT_FAILURE;

    runtime.Shutdown();
    if (runtime.GetState() != GameRuntimeState::Uninitialized) return EXIT_FAILURE;
    if (runtime.Jobs().IsRunning()) return EXIT_FAILURE;
    if (runtime.GetStateTransitionCount() != 4) return EXIT_FAILURE;

    std::cout << "Runtime lifecycle facade passed\n";
    return EXIT_SUCCESS;
}
