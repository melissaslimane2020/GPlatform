#pragma once

#include "GPlatform/Scene/SceneRuntimeSyncTypes.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace GPlatform::Scene
{
    struct SceneRuntimeSyncConsumerDiagnostics
    {
        std::uint64_t id = 0;
        std::string name;
        std::uint64_t worldId = 0;
        std::uint64_t acknowledgedCursor = 0;
        std::uint64_t sceneGeneration = 0;
        std::uint64_t retryCount = 0;
        std::uint64_t lastFailureFrame = 0;
        bool initialized = false;
        bool healthy = true;
        std::string lastFailure;
    };

    // Returned by value: this is a detached diagnostic snapshot and does not
    // expose mutable dispatcher records or invoke consumer code.
    struct SceneRuntimeSyncDiagnostics
    {
        std::uint64_t frame = 0;
        std::uint64_t worldId = 0;
        std::uint64_t journalCursor = 0;
        std::string sceneId;
        std::uint64_t sceneGeneration = 0;
        SceneRuntimeSyncStats stats;
        std::vector<SceneRuntimeSyncConsumerDiagnostics> consumers;
    };
}
