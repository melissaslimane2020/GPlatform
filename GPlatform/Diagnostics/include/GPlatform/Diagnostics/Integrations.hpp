#pragma once
#include <cstdint>
namespace GPlatform::Diagnostics::Integrations {
void RecordFrameTime(double milliseconds);
void RecordSceneEntities(std::uint64_t count);
void RecordRendererCpuMilliseconds(double milliseconds);
void RecordAudioUnderrun();
void RecordEventDispatch(std::uint64_t count=1);
void RecordMemoryUsage(std::uint64_t bytes);
void RecordProjectSaveFailure();
void RecordPluginFailure();
}
