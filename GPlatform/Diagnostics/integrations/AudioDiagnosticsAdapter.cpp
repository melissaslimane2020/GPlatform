#include "GPlatform/Diagnostics/Diagnostics.hpp"
namespace GPlatform::Diagnostics::Integrations { void RecordAudioUnderrun(){DiagnosticsService::Instance().Metrics().GetCounter("audio.underruns")->Increment();} }
