#include <GPlatform/Runtime/Android/AndroidLifecycleState.hpp>

#include <cstdlib>
#include <iostream>

using GPlatform::Runtime::Android::LifecycleEvent;
using GPlatform::Runtime::Android::LifecycleState;

namespace {
int failures = 0;
#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "FAIL: " #condition " at line " << __LINE__ << '\n'; \
        ++failures; \
    } \
} while (false)
}

int main() {
    LifecycleState state;
    CHECK(!state.canPresent());
    CHECK(!state.canAcceptGameplayInput());

    CHECK(state.apply(LifecycleEvent::SurfaceCreated));
    CHECK(state.surfaceGeneration == 1);
    CHECK(!state.canPresent());
    CHECK(state.apply(LifecycleEvent::SurfaceCreated));
    CHECK(state.surfaceGeneration == 1);

    CHECK(state.apply(LifecycleEvent::Start));
    CHECK(state.apply(LifecycleEvent::Resume));
    CHECK(state.canPresent());
    CHECK(!state.canAcceptGameplayInput());
    CHECK(state.apply(LifecycleEvent::FocusGained));
    CHECK(state.canAcceptGameplayInput());

    CHECK(state.apply(LifecycleEvent::Pause));
    CHECK(!state.canPresent());
    CHECK(!state.canAcceptGameplayInput());
    CHECK(state.surfaceAvailable);

    CHECK(state.apply(LifecycleEvent::Resume));
    CHECK(state.canPresent());
    CHECK(state.canAcceptGameplayInput());

    CHECK(state.apply(LifecycleEvent::Stop));
    CHECK(!state.canPresent());
    CHECK(!state.started);
    CHECK(!state.focused);
    CHECK(state.surfaceAvailable);

    // Android may start the same Activity instance again after onStop.
    CHECK(state.apply(LifecycleEvent::Start));
    CHECK(state.apply(LifecycleEvent::Resume));
    CHECK(state.canPresent());
    CHECK(!state.canAcceptGameplayInput());
    CHECK(state.apply(LifecycleEvent::FocusGained));
    CHECK(state.canAcceptGameplayInput());

    CHECK(state.apply(LifecycleEvent::SurfaceDestroyed));
    CHECK(!state.canPresent());
    CHECK(!state.surfaceAvailable);
    CHECK(state.apply(LifecycleEvent::SurfaceCreated));
    CHECK(state.surfaceGeneration == 2);
    CHECK(state.canPresent());

    CHECK(state.apply(LifecycleEvent::Destroy));
    CHECK(state.destroyed);
    CHECK(!state.canPresent());
    CHECK(!state.canAcceptGameplayInput());
    CHECK(!state.apply(LifecycleEvent::Start));
    CHECK(!state.apply(LifecycleEvent::SurfaceCreated));

    if (failures != 0) {
        std::cerr << failures << " lifecycle checks failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All Android lifecycle state checks passed\n";
    return EXIT_SUCCESS;
}
