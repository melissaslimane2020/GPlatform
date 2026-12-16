#include "GPlatform/Diagnostics/Diagnostics.hpp"
namespace GPlatform::Diagnostics::Integrations { void RecordProjectSaveFailure(){DiagnosticsService::Instance().Metrics().GetCounter("project.save_failures")->Increment();} }
