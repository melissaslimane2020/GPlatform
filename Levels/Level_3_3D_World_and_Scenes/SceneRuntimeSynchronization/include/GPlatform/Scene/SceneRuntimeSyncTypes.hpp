#pragma once

#include "GPlatform/Scene/World.hpp"

#include <atomic>
#include <cstddef>
#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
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

    enum class SceneRuntimeSyncFailureKind : std::uint8_t
    {
        None,
        Cancelled,
        DeadlineExceeded,
        ConsumerException,
        NonStandardException,
        SnapshotFailure,
        RetryableFailure,
        PermanentFailure
    };

    class SceneRuntimeSyncConsumerFailure final : public std::runtime_error
    {
    public:
        SceneRuntimeSyncConsumerFailure(SceneRuntimeSyncFailureKind kind, const std::string& message)
            : std::runtime_error(message), m_kind(kind)
        {
            if (kind != SceneRuntimeSyncFailureKind::RetryableFailure &&
                kind != SceneRuntimeSyncFailureKind::PermanentFailure)
                throw std::invalid_argument("Typed consumer failure must be retryable or permanent.");
        }

        [[nodiscard]] SceneRuntimeSyncFailureKind Kind() const noexcept { return m_kind; }

    private:
        SceneRuntimeSyncFailureKind m_kind;
    };

    // Copyable cancellation token. The source owns the mutable state; callbacks
    // may poll this token from any thread without touching dispatcher state.
    class SceneRuntimeSyncCancellation final
    {
    public:
        SceneRuntimeSyncCancellation() = default;

        [[nodiscard]] bool IsCancellationRequested() const noexcept
        {
            return m_state && m_state->load(std::memory_order_acquire);
        }

    private:
        friend class SceneRuntimeSyncCancellationSource;
        explicit SceneRuntimeSyncCancellation(std::shared_ptr<const std::atomic_bool> state)
            : m_state(std::move(state)) {}
        std::shared_ptr<const std::atomic_bool> m_state;
    };

    class SceneRuntimeSyncCancellationSource final
    {
    public:
        SceneRuntimeSyncCancellationSource()
            : m_state(std::make_shared<std::atomic_bool>(false)) {}

        [[nodiscard]] SceneRuntimeSyncCancellation Token() const noexcept
        {
            return SceneRuntimeSyncCancellation(m_state);
        }

        void Cancel() noexcept
        {
            m_state->store(true, std::memory_order_release);
        }

        // Re-arm the same shared token so already-registered consumers observe it.
        void Reset() noexcept
        {
            m_state->store(false, std::memory_order_release);
        }

    private:
        std::shared_ptr<std::atomic_bool> m_state;
    };

    struct SceneRuntimeSyncDeadline
    {
        using Clock = std::chrono::steady_clock;
        Clock::time_point timePoint = Clock::time_point::max();

        [[nodiscard]] bool IsSet() const noexcept
        {
            return timePoint != Clock::time_point::max();
        }

        [[nodiscard]] bool IsExpired() const noexcept
        {
            return IsSet() && Clock::now() >= timePoint;
        }

        [[nodiscard]] Clock::duration Remaining() const noexcept
        {
            if (!IsSet()) return Clock::duration::max();
            const auto now = Clock::now();
            return now >= timePoint ? Clock::duration::zero() : timePoint - now;
        }
    };

    struct SceneRuntimeSyncConsumerOptions
    {
        // Zero disables the deadline. A deadline is cooperative: synchronous
        // callbacks must poll context.deadline or return promptly.
        std::chrono::nanoseconds timeout = std::chrono::nanoseconds::zero();
        SceneRuntimeSyncCancellation cancellation;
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

    // A delivery ID is stable across retries of the same unacknowledged callback.
    // IDs are coordinator-local, not globally unique across processes.
    struct SceneRuntimeSyncContext
    {
        std::string sceneId;
        std::uint64_t sceneGeneration = 0;
        std::uint64_t frame = 0;
        bool fullResynchronization = false;
        WorldChangeBatch changes;
        SceneRuntimeSyncRecoveryReason recoveryReason = SceneRuntimeSyncRecoveryReason::None;
        std::shared_ptr<const SceneRuntimeSyncSnapshot> snapshot;
        // Appended to preserve the order of the pre-existing aggregate fields.
        std::uint64_t batchId = 0;
        // Sequence values are comparable only within one journal epoch.
        std::uint64_t journalEpoch = 0;
        // Inclusive bounds. False means full resync or an empty incremental delivery;
        // in that case changes.nextCursor is the represented high-water boundary.
        std::uint64_t firstSequence = 0;
        std::uint64_t lastSequence = 0;
        bool hasSequenceRange = false;
        SceneRuntimeSyncCancellation cancellation;
        SceneRuntimeSyncDeadline deadline;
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
        std::uint64_t cancelledDeliveries = 0;
        std::uint64_t deadlineExceededDeliveries = 0;
        std::uint64_t retryableConsumerFailures = 0;
        std::uint64_t permanentConsumerFailures = 0;
        std::size_t journalRetainedRecords = 0;
    };
}
