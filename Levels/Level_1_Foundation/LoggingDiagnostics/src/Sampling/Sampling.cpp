#include "GPlatform/Diagnostics/Sampling/Sampling.hpp"
#include <algorithm>
#include <cmath>
#include <functional>

namespace GPlatform::Diagnostics {
bool AlwaysOnSampler::ShouldSample(std::string_view, bool, bool) const noexcept { return true; }
bool AlwaysOffSampler::ShouldSample(std::string_view, bool, bool) const noexcept { return false; }
ProbabilitySampler::ProbabilitySampler(double probability)
    : probability_(std::isfinite(probability) ? std::clamp(probability, 0.0, 1.0) : 0.0) {}
bool ProbabilitySampler::ShouldSample(std::string_view traceId, bool, bool) const noexcept {
    if (probability_ <= 0.0) return false;
    if (probability_ >= 1.0) return true;
    if (traceId.empty()) return false;
    const auto hash = static_cast<std::uint64_t>(std::hash<std::string_view>{}(traceId));
    const long double unit = static_cast<long double>(hash) /
        static_cast<long double>(UINT64_MAX);
    return unit < probability_;
}
double ProbabilitySampler::Probability() const noexcept { return probability_; }
ParentBasedSampler::ParentBasedSampler(const ISampler& rootSampler) noexcept : rootSampler_(rootSampler) {}
bool ParentBasedSampler::ShouldSample(std::string_view traceId, bool parentSampled, bool hasParent) const noexcept {
    return hasParent ? parentSampled : rootSampler_.ShouldSample(traceId, false, false);
}
}
