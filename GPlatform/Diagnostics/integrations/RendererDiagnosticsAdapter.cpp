#include "GPlatform/Diagnostics/Diagnostics.hpp"
namespace GPlatform::Diagnostics::Integrations { void RecordRendererCpuMilliseconds(double ms){DiagnosticsService::Instance().Metrics().GetHistogram("renderer.cpu_ms")->Observe(ms);} }
