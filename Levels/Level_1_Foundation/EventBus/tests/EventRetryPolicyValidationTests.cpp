#include <GPlatform/Events/EventRetryPolicy.hpp>

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>

using namespace GPlatform::Events;
using namespace std::chrono_literals;

int main() {
    // The default policy is valid and produces the documented exponential
    // schedule, capped at maxDelay.
    EventRetryPolicy policy;
    assert(policy.Valid());
    assert(policy.DelayFor(1) == 10ms);
    assert(policy.DelayFor(2) == 20ms);
    assert(policy.DelayFor(3) == 40ms);

    EventRetryPolicy capped;
    capped.initialDelay = 100ms;
    capped.maxDelay = 250ms;
    capped.multiplier = 3.0;
    capped.jitterRatio = 0.0;
    assert(capped.Valid());
    assert(capped.DelayFor(1) == 100ms);
    assert(capped.DelayFor(2) == 250ms);
    assert(capped.DelayFor(3) == 250ms);
    assert(capped.DelayFor(std::numeric_limits<std::uint32_t>::max()) == 250ms);

    // Invalid configurations must be rejected consistently by Valid() and
    // must not produce a usable retry delay.
    auto invalid = policy;
    invalid.maxAttempts = 0;
    assert(!invalid.Valid());
    assert(invalid.DelayFor(1) == 0ms);

    invalid = policy;
    invalid.initialDelay = -1ms;
    assert(!invalid.Valid());

    invalid = policy;
    invalid.maxDelay = policy.initialDelay - 1ms;
    assert(!invalid.Valid());

    invalid = policy;
    invalid.multiplier = 0.999;
    assert(!invalid.Valid());

    invalid = policy;
    invalid.multiplier = std::numeric_limits<double>::infinity();
    assert(!invalid.Valid());

    invalid = policy;
    invalid.multiplier = std::numeric_limits<double>::quiet_NaN();
    assert(!invalid.Valid());

    invalid = policy;
    invalid.jitterRatio = -0.001;
    assert(!invalid.Valid());

    invalid = policy;
    invalid.jitterRatio = 1.001;
    assert(!invalid.Valid());

    invalid = policy;
    invalid.jitterRatio = std::numeric_limits<double>::quiet_NaN();
    assert(!invalid.Valid());

    invalid = policy;
    invalid.jitterRatio = std::numeric_limits<double>::infinity();
    assert(!invalid.Valid());

    // Jitter is deterministic for a stable event seed and attempt number,
    // remains non-negative, and never exceeds the configured maximum.
    EventRetryPolicy jittered;
    jittered.initialDelay = 100ms;
    jittered.maxDelay = 400ms;
    jittered.multiplier = 2.0;
    jittered.jitterRatio = 0.5;
    assert(jittered.Valid());
    for (std::uint32_t attempt = 1; attempt <= 32; ++attempt) {
        const auto first = jittered.DelayForJittered(attempt, 0x12345678ULL);
        const auto repeated = jittered.DelayForJittered(attempt, 0x12345678ULL);
        assert(first == repeated);
        assert(first >= 0ms);
        assert(first <= jittered.maxDelay);
    }

    // A zero jitter ratio is exactly equivalent to the non-jittered policy.
    jittered.jitterRatio = 0.0;
    assert(jittered.Valid());
    for (std::uint32_t attempt = 1; attempt <= 32; ++attempt)
        assert(jittered.DelayForJittered(attempt, 99) == jittered.DelayFor(attempt));
}
