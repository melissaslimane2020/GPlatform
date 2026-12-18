#pragma once

#include "GPlatform/Scene/World.hpp"

#include <cstddef>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    class SceneRuntimeSyncDispatcher;

    enum class SceneRuntimeSyncRecoveryReason : std::uint8_t
    {
        None,
        InitialRegistration,
        SceneGenerationChanged,
        WorldIdentityChanged,
        JournalGap,
        ConsumerLagExceeded
    };

    // A snapshot is an immutable, owned payload captured at one exact World
    // journal cursor. Payload is type-erased so SRS does not own ECS component
    // schemas; consumers recover their declared payload type with PayloadAs<T>().
    class SceneRuntimeSyncSnapshot final
    {
    public:
        using Payload = std::shared_ptr<const void>;

        [[nodiscard]] const std::string& SceneId() const noexcept { return m_sceneId; }
        [[nodiscard]] std::uint64_t SceneGeneration() const noexcept { return m_sceneGeneration; }
        [[nodiscard]] std::uint64_t WorldId() const noexcept { return m_worldId; }
        [[nodiscard]] std::uint64_t Frame() const noexcept { return m_frame; }
        [[nodiscard]] std::uint64_t JournalCursor() const noexcept { return m_journalCursor; }
        [[nodiscard]] const Payload& Data() const noexcept { return m_payload; }

        template<class T>
        [[nodiscard]] std::shared_ptr<const T> PayloadAs() const noexcept
        {
            return std::static_pointer_cast<const T>(m_payload);
        }

    private:
        friend class SceneRuntimeSyncDispatcher;

        SceneRuntimeSyncSnapshot(std::string sceneId, std::uint64_t sceneGeneration,
            std::uint64_t worldId, std::uint64_t frame, std::uint64_t journalCursor,
            Payload payload)
            : m_sceneId(std::move(sceneId)),
              m_sceneGeneration(sceneGeneration),
              m_worldId(worldId),
              m_frame(frame),
              m_journalCursor(journalCursor),
              m_payload(std::move(payload))
        {
        }

        const std::string m_sceneId;
        const std::uint64_t m_sceneGeneration;
        const std::uint64_t m_worldId;
        const std::uint64_t m_frame;
        const std::uint64_t m_journalCursor;
        const Payload m_payload;
    };

    struct SceneRuntimeSyncContext
    {
        std::string sceneId;
        std::uint64_t sceneGeneration = 0;
        std::uint64_t frame = 0;
        bool fullResynchronization = false;
        WorldChangeBatch changes;
        SceneRuntimeSyncRecoveryReason recoveryReason = SceneRuntimeSyncRecoveryReason::None;
        std::shared_ptr<const SceneRuntimeSyncSnapshot> snapshot;
    };

    struct SceneRuntimeSyncRetentionPolicy
    {
        std::size_t maxBatchRecords = 512;
        std::uint64_t maxLagFrames = 120;
        std::uint64_t maxPendingChanges = 2048;
    };

    struct SceneRuntimeSyncStats
    {
        std::uint64_t frames = 0;
        std::uint64_t deliveredBatches = 0;
        std::uint64_t deliveredChanges = 0;
        std::uint64_t fullResynchronizations = 0;
        std::uint64_t consumerFailures = 0;
        std::size_t consumers = 0;
        std::uint64_t consumerRetries = 0;
        std::uint64_t snapshotFailures = 0;
        std::uint64_t slowConsumerCalls = 0;
        std::uint64_t totalConsumerDurationNanoseconds = 0;
        std::uint64_t maxConsumerDurationNanoseconds = 0;
        std::uint64_t journalDroppedRecords = 0;
        std::size_t journalRetainedRecords = 0;
    };
}
