#include <GPlatform/Runtime/Android/AndroidLifecycleState.hpp>

#include <cassert>

using GPlatform::Runtime::Android::LifecycleEvent;
using GPlatform::Runtime::Android::LifecycleState;

int main() {
    LifecycleState state;
    assert(!state.canPresent());

    assert(state.apply(LifecycleEvent::SurfaceCreated));
    assert(!state.canPresent());

    assert(state.apply(LifecycleEvent::Resume));
    assert(state.canPresent());

    assert(state.apply(LifecycleEvent::Pause));
    assert(!state.canPresent());
    assert(state.surfaceAvailable);

    assert(state.apply(LifecycleEvent::Resume));
    assert(state.canPresent());

    assert(state.apply(LifecycleEvent::SurfaceDestroyed));
    assert(!state.canPresent());
    assert(!state.surfaceAvailable);

    assert(state.apply(LifecycleEvent::Stop));
    assert(state.stopped);
    assert(!state.canPresent());
    assert(!state.apply(LifecycleEvent::Resume));
}
