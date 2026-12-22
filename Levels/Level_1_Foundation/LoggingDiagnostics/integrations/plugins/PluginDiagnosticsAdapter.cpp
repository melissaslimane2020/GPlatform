#include "GPlatform/Diagnostics/Diagnostics.hpp"
namespace GPlatform::Diagnostics::Integrations { void RecordPluginFailure(){DiagnosticsService::Instance().Metrics().GetCounter("plugins.failures")->Increment();} }
