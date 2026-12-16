#include "GPlatform/Diagnostics/Diagnostics.hpp"
namespace GPlatform::Diagnostics::Integrations { void RecordSceneEntities(std::uint64_t count){DiagnosticsService::Instance().Metrics().GetGauge("scene.entities")->Set(static_cast<double>(count));} }
