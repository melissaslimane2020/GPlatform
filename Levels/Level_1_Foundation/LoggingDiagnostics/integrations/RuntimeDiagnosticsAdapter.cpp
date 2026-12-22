#include "GPlatform/Diagnostics/Diagnostics.hpp"
namespace GPlatform::Diagnostics::Integrations { void RecordFrameTime(double ms){auto&d=DiagnosticsService::Instance();d.Metrics().GetHistogram("runtime.frame_ms")->Observe(ms);d.Metrics().GetCounter("runtime.frames")->Increment();} }
