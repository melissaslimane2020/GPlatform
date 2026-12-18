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
        std::uint64_t lastDurationNanoseconds = 0;
        std::uint64_t maxDurationNanoseconds = 0;
        std::uint64_t slowCallCount = 0;
        std::uint64_t lastSlowFrame = 0;
        bool exceededBudgetLastCall = false;
        bool initialized = false;
        bool healthy = true;
        std::string lastFailure;
        SceneRuntimeSyncFailureKind lastFailureKind = SceneRuntimeSyncFailureKind::None;
        std::uint64_t pendingChangeCount = 0;
        std::uint64_t framesSinceLastSuccess = 0;
        bool lagging = false;
    };

    struct SceneRuntimeSyncLogEntry
    {
        std::uint64_t frame = 0;
        std::uint64_t consumerId = 0;
        std::string consumerName;
        std::string event;
        std::string message;
    };

    // Slow callbacks are reported, not skipped: delivery remains synchronous and
    // ordered so a slow consumer cannot silently lose journal changes. The budget
    // is a soft diagnostic threshold, not a preemptive deadline.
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
        std::size_t journalRetainedRecords = 0;
        std::uint64_t journalOldestCursor = 0;
        std::uint64_t journalDroppedRecords = 0;
        std::vector<SceneRuntimeSyncLogEntry> recentLogs;
        std::uint64_t droppedLogEntries = 0;
    };
}
