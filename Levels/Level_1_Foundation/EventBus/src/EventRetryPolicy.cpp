#include "GPlatform/Events/EventRetryPolicy.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
namespace GPlatform::Events {
bool EventRetryPolicy::Valid() const noexcept {
    return maxAttempts > 0 && initialDelay.count() >= 0 &&
           maxDelay >= initialDelay && multiplier >= 1.0 &&
           std::isfinite(multiplier) && std::isfinite(jitterRatio) &&
           jitterRatio >= 0.0 && jitterRatio <= 1.0;
}
std::chrono::milliseconds EventRetryPolicy::DelayFor(std::uint32_t attempt) const noexcept {
    if (!Valid()) return {};
    long double delay = static_cast<long double>(initialDelay.count());
    for (std::uint32_t i = 1; i < attempt && delay < maxDelay.count(); ++i)
        delay *= static_cast<long double>(multiplier);
    return std::chrono::milliseconds(static_cast<std::int64_t>(
        std::min(delay, static_cast<long double>(maxDelay.count()))));
}
std::chrono::milliseconds EventRetryPolicy::DelayForJittered(
    std::uint32_t attempt, std::uint64_t entropy) const noexcept {
    const auto base = DelayFor(attempt);
    if (!Valid() || jitterRatio == 0.0 || base.count() == 0) return base;
    entropy += 0x9e3779b97f4a7c15ULL + static_cast<std::uint64_t>(attempt);
    entropy = (entropy ^ (entropy >> 30)) * 0xbf58476d1ce4e5b9ULL;
    entropy = (entropy ^ (entropy >> 27)) * 0x94d049bb133111ebULL;
    entropy ^= entropy >> 31;
    const long double unit = static_cast<long double>(entropy) /
        static_cast<long double>(std::numeric_limits<std::uint64_t>::max());
    const long double factor = 1.0L +
        (2.0L * unit - 1.0L) * static_cast<long double>(jitterRatio);
    const long double adjusted = static_cast<long double>(base.count()) * factor;
    return std::chrono::milliseconds(static_cast<std::int64_t>(
        std::clamp(adjusted, 0.0L, static_cast<long double>(maxDelay.count()))));
}
} // namespace GPlatform::Events
