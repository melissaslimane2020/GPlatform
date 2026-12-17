#pragma once

#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Diagnostics/Core/DiagnosticsApi.hpp"

#include <utility>

namespace GPlatform::Diagnostics::Adapters {

template <typename Callable>
auto SubmitWithTraceContext(GPlatform::Core::JobSystem& jobs, Callable&& callable) {
    return jobs.Submit(BindTraceContext(std::forward<Callable>(callable)));
}

template <typename Callable>
auto SubmitWithTraceContext(GPlatform::Core::JobSystem& jobs,
    GPlatform::Core::JobPriority priority, Callable&& callable) {
    return jobs.Submit(priority, BindTraceContext(std::forward<Callable>(callable)));
}

} // namespace GPlatform::Diagnostics::Adapters
