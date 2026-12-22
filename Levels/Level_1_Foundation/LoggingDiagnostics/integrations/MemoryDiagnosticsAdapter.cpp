#include "GPlatform/Diagnostics/Diagnostics.hpp"
namespace GPlatform::Diagnostics::Integrations { void RecordMemoryUsage(std::uint64_t bytes){DiagnosticsService::Instance().Metrics().GetGauge("memory.bytes")->Set(static_cast<double>(bytes));} }
