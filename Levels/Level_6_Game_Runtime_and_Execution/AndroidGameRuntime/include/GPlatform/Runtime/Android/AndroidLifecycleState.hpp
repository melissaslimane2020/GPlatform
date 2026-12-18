#pragma once

#include <cstdint>
#include <limits>

namespace GPlatform::Runtime::Android {

enum class LifecycleEvent : std::uint8_t {
    Start,
    Resume,
    Pause,
    Stop,
    FocusGained,
    FocusLost,
    SurfaceCreated,
    SurfaceDestroyed,
    Destroy
};

// Platform-neutral projection of Android activity and native-window state.
// Stop is reversible (a later Start/Resume is legal); Destroy is terminal.
struct LifecycleState final {
    bool started{false};
    bool resumed{false};
    bool focused{false};
    bool surfaceAvailable{false};
    bool destroyed{false};
    std::uint64_t surfaceGeneration{0};

    [[nodiscard]] constexpr bool apply(LifecycleEvent event) noexcept {
        if (destroyed) {
            return false;
        }

        switch (event) {
        case LifecycleEvent::Start:
            started = true;
            break;
        case LifecycleEvent::Resume:
            started = true;
            resumed = true;
            break;
        case LifecycleEvent::Pause:
            resumed = false;
            break;
        case LifecycleEvent::Stop:
            resumed = false;
            started = false;
            focused = false;
            break;
        case LifecycleEvent::FocusGained:
            focused = true;
            break;
        case LifecycleEvent::FocusLost:
            focused = false;
            break;
        case LifecycleEvent::SurfaceCreated:
            if (!surfaceAvailable) {
                if (surfaceGeneration == std::numeric_limits<std::uint64_t>::max()) {
                    return false; // Never alias a stale generation after counter exhaustion.
                }
                ++surfaceGeneration;
            }
            surfaceAvailable = true;
            break;
        case LifecycleEvent::SurfaceDestroyed:
            surfaceAvailable = false;
            break;
        case LifecycleEvent::Destroy:
            started = false;
            resumed = false;
            focused = false;
            surfaceAvailable = false;
            destroyed = true;
            break;
        }
        return true;
    }

    [[nodiscard]] constexpr bool canPresent() const noexcept {
        return started && resumed && surfaceAvailable && !destroyed;
    }

    [[nodiscard]] constexpr bool canAcceptGameplayInput() const noexcept {
        return canPresent() && focused;
    }
};

} // namespace GPlatform::Runtime::Android
