#pragma once
#include "SubsystemErrors.hpp"
#include <functional>

namespace GPlatform::Subsystems {

// Legacy void cleanup callbacks remain supported. New integrations should use
// result-bearing callbacks so cleanup failures retain their original error.
struct LifecycleCallbacks {
    std::function<Result<void>()> initialize;
    std::function<Result<void>()> start;
    std::function<void()> stop;
    std::function<void()> shutdown;
    std::function<Result<void>()> stop_result;
    std::function<Result<void>()> shutdown_result;
};

} // namespace GPlatform::Subsystems
