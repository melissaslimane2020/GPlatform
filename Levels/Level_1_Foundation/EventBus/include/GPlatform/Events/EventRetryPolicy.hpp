#pragma once
#pragma once
#include <chrono>
#include <cstdint>
namespace GPlatform::Events {
struct EventRetryPolicy {
    std::uint32_t maxAttempts = 3;
    std::chrono::milliseconds initialDelay{10};
    std::chrono::milliseconds maxDelay{1000};
    double multiplier = 2.0;
    double jitterRatio = 0.2;
    bool Valid() const noexcept;
    std::chrono::milliseconds DelayFor(std::uint32_t attempt) const noexcept;
    std::chrono::milliseconds DelayForJittered(
        std::uint32_t attempt, std::uint64_t entropy) const noexcept;
};
} // namespace GPlatform::Events
