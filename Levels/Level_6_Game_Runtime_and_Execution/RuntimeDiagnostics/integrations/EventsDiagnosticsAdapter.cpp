#include "GPlatform/Diagnostics/Diagnostics.hpp"
namespace GPlatform::Diagnostics::Integrations { void RecordEventDispatch(std::uint64_t count){DiagnosticsService::Instance().Metrics().GetCounter("events.dispatched")->Increment(count);} }
