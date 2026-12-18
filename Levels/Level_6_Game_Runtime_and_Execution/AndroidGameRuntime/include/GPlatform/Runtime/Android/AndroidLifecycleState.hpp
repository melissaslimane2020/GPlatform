#pragma once

#include <cstdint>

namespace GPlatform::Runtime::Android {

enum class LifecycleEvent : std::uint8_t {
    Resume,
    Pause,
    SurfaceCreated,
    SurfaceDestroyed,
    Stop
};

struct LifecycleState final {
    bool foreground{false};
    bool surfaceAvailable{false};
    bool stopped{false};

    // Returns false for an event that cannot be applied after Stop.
    [[nodiscard]] constexpr bool apply(LifecycleEvent event) noexcept {
        if (stopped && event != LifecycleEvent::Stop) {
            return false;
        }

        switch (event) {
        case LifecycleEvent::Resume:
            foreground = true;
            break;
        case LifecycleEvent::Pause:
            foreground = false;
            break;
        case LifecycleEvent::SurfaceCreated:
            surfaceAvailable = true;
            break;
        case LifecycleEvent::SurfaceDestroyed:
            surfaceAvailable = false;
            break;
        case LifecycleEvent::Stop:
            foreground = false;
            surfaceAvailable = false;
            stopped = true;
            break;
        }
        return true;
    }

    [[nodiscard]] constexpr bool canPresent() const noexcept {
        return foreground && surfaceAvailable && !stopped;
    }
};

} // namespace GPlatform::Runtime::Android
