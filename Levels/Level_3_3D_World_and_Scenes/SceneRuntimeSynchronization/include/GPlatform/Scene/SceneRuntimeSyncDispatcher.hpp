#pragma once

#include "GPlatform/Scene/SceneRuntimeSyncDiagnostics.hpp"
#include "GPlatform/Scene/SceneRuntimeSyncRecovery.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <functional>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    class SceneRuntimeSyncDispatcher final
    {
    public:
        using Consumer = std::function<void(const World&, const SceneRuntimeSyncContext&)>;
        using SnapshotProvider = std::function<SceneRuntimeSyncSnapshot::Payload(const World&)>;
        using Duration = std::chrono::nanoseconds;

        // Shared gate between dispatch and an owning Subscription. Close waits
        // for an in-flight callback, while recursive locking permits self-close.
        struct SubscriptionState
        {
            std::recursive_mutex callbackMutex;
            std::atomic_bool active{ true };
            std::shared_ptr<Consumer> callback;
        };

        static constexpr Duration DefaultSlowConsumerBudget{5'000'000};
        static constexpr std::size_t MaxConsumers = 64;
        static constexpr std::size_t MaxConsumerNameLength = 128;
        static constexpr std::size_t MaxDiagnosticEntries = 128;
        static constexpr std::size_t MaxDiagnosticMessageLength = 256;

        SceneRuntimeSyncDispatcher() = default;
        SceneRuntimeSyncDispatcher(const SceneRuntimeSyncDispatcher&) = delete;
        SceneRuntimeSyncDispatcher& operator=(const SceneRuntimeSyncDispatcher&) = delete;

        [[nodiscard]] std::uint64_t RegisterConsumer(std::string name, Consumer callback,
            const SceneRuntimeSyncConsumerOptions& options = {},
            std::shared_ptr<SubscriptionState>* subscriptionState = nullptr)
        {
            EnsureManagementAllowed();
            PruneClosedConsumers();
            if (name.empty() || !callback)
                throw std::invalid_argument("Scene runtime synchronization consumer requires a name and callback.");
            if (options.timeout < Duration::zero())
                throw std::invalid_argument("Consumer deadline timeout cannot be negative.");
            if (name.size() > MaxConsumerNameLength)
                throw std::length_error("Scene runtime synchronization consumer name exceeds its limit.");
            if (m_consumers.size() >= MaxConsumers)
                throw std::length_error("Scene runtime synchronization consumer limit exceeded.");
            for (const auto& consumer : m_consumers)
                if (consumer.name == name)
                    throw std::invalid_argument("Scene runtime synchronization consumer name is already registered.");
            if (m_nextConsumerId == 0 || m_nextConsumerId == (std::numeric_limits<std::uint64_t>::max)())
                throw std::overflow_error("Scene runtime synchronization consumer ID space exhausted.");

            const auto id = m_nextConsumerId++;
            auto state = std::make_shared<SubscriptionState>();
            state->callback = std::make_shared<Consumer>(std::move(callback));
            m_consumers.push_back(ConsumerRecord{id, std::move(name), options, state});
            if (subscriptionState) *subscriptionState = std::move(state);
            return id;
        }

        [[nodiscard]] bool UnregisterConsumer(std::uint64_t id)
        {
            EnsureManagementAllowed();
            const auto found = std::find_if(m_consumers.begin(), m_consumers.end(),
                [id](const ConsumerRecord& consumer) { return consumer.id == id; });
            if (found == m_consumers.end()) return false;
            {
                std::lock_guard<std::recursive_mutex> callbackLock(found->subscriptionState->callbackMutex);
                found->subscriptionState->active.store(false, std::memory_order_release);
                found->subscriptionState->callback.reset();
            }
            m_consumers.erase(found);
            return true;
        }

        // A soft budget: overruns are measured and exposed in diagnostics, but
        // callbacks are never skipped or detached from the owner thread.
        void SetSlowConsumerBudget(Duration budget)
        {
            EnsureManagementAllowed();
            if (budget <= Duration::zero())
                throw std::invalid_argument("Slow-consumer budget must be positive.");
            m_slowConsumerBudget = budget;
        }

        [[nodiscard]] Duration SlowConsumerBudget() const noexcept
        {
            return m_slowConsumerBudget;
        }

        void SetSnapshotProvider(SnapshotProvider provider)
        {
            EnsureManagementAllowed();
            m_snapshotProvider = std::move(provider);
        }

        void SetRetentionPolicy(const SceneRuntimeSyncRetentionPolicy& policy)
        {
            EnsureManagementAllowed();
            if (policy.maxBatchRecords == 0 ||
                policy.maxBatchRecords > World::MaxChangeJournalRecords ||
                policy.maxLagFrames == 0 || policy.maxPendingChanges == 0 ||
                policy.maxPendingChanges > World::MaxChangeJournalRecords)
                throw std::invalid_argument("Scene runtime synchronization retention policy is outside supported bounds.");
            m_retentionPolicy = policy;
        }

        [[nodiscard]] SceneRuntimeSyncRetentionPolicy GetRetentionPolicy() const noexcept
        {
            return m_retentionPolicy;
        }

        [[nodiscard]] SceneRuntimeSyncStats Stats() const noexcept
        {
            auto result = m_stats;
            result.consumers = ActiveConsumerCount();
            return result;
        }

        [[nodiscard]] SceneRuntimeSyncDiagnostics Diagnostics() const
        {
            SceneRuntimeSyncDiagnostics result;
            result.frame = m_frame;
            result.worldId = m_lastWorldId;
            result.journalCursor = m_lastJournalCursor;
            result.sceneId = m_lastSceneId;
            result.sceneGeneration = m_lastSceneGeneration;
            result.stats = Stats();
            result.journalRetainedRecords = m_lastJournalRetainedRecords;
            result.journalOldestCursor = m_lastJournalOldestCursor;
            result.journalDroppedRecords = m_lastJournalDroppedRecords;
            result.recentLogs = m_recentLogs;
            result.droppedLogEntries = m_droppedLogEntries;
            result.consumers.reserve(ActiveConsumerCount());
            for (const auto& consumer : m_consumers)
            {
                if (!consumer.subscriptionState->active.load(std::memory_order_acquire)) continue;
                const std::uint64_t pending = m_lastJournalCursor > consumer.cursor
                    ? m_lastJournalCursor - consumer.cursor : 0;
                const std::uint64_t lagFrames = pending > 0 && consumer.pendingSinceFrame > 0 &&
                    m_frame >= consumer.pendingSinceFrame
                    ? m_frame - consumer.pendingSinceFrame : 0;
                result.consumers.push_back(SceneRuntimeSyncConsumerDiagnostics{
                    consumer.id, consumer.name, consumer.worldId, consumer.cursor,
                    consumer.generation, consumer.retryCount, consumer.lastFailureFrame,
                    consumer.lastDurationNanoseconds, consumer.maxDurationNanoseconds,
                    consumer.slowCallCount, consumer.lastSlowFrame, consumer.exceededBudgetLastCall,
                    consumer.initialized, consumer.healthy, consumer.lastFailure,
                    consumer.lastFailureKind, pending, lagFrames, pending > 0 &&
                        (pending > m_retentionPolicy.maxPendingChanges ||
                         lagFrames > m_retentionPolicy.maxLagFrames)});
            }
            return result;
        }

        void Dispatch(const std::string& sceneId, std::uint64_t sceneGeneration, World& world)
        {
            const auto currentThread = std::this_thread::get_id();
            if (m_ownerThread == std::thread::id{}) m_ownerThread = currentThread;
            else if (m_ownerThread != currentThread)
                throw std::logic_error("Scene runtime synchronization ran on a non-owner thread.");
            if (m_dispatching)
                throw std::logic_error("Scene runtime synchronization cannot be recursive.");
            if (sceneId.empty()) return;
            PruneClosedConsumers();
            if (m_frame == (std::numeric_limits<std::uint64_t>::max)())
                throw std::overflow_error("Scene runtime synchronization frame space exhausted.");

            ++m_frame;
            Increment(m_stats.frames);
            m_lastSceneId = sceneId;
            m_lastSceneGeneration = sceneGeneration;
            UpdateJournalEpoch(world);
            m_lastWorldId = world.GetWorldId();
            m_lastJournalCursor = world.GetChangeCursor();
            m_dispatching = true;
            struct DispatchGuard
            {
                bool& flag;
                ~DispatchGuard() { flag = false; }
            } guard{m_dispatching};

            // Compute each consumer's recovery plan once. Besides avoiding a
            // second journal scan/copy, this fixes the delivery range before any
            // external snapshot-provider code is invoked.
            const std::uint64_t currentCursor = world.GetChangeCursor();
            std::vector<SceneRuntimeSyncRecoveryPlan> plans;
            plans.reserve(m_consumers.size());
            bool needsSnapshot = false;
            for (auto& consumer : m_consumers)
            {
                const std::uint64_t pendingBeforePlan = currentCursor > consumer.cursor
                    ? currentCursor - consumer.cursor : 0;
                if (pendingBeforePlan > 0)
                {
                    if (consumer.pendingSinceFrame == 0)
                        consumer.pendingSinceFrame = m_frame;
                }
                else consumer.pendingSinceFrame = 0;

                auto plan = SceneRuntimeSyncRecovery::Prepare(world, consumer.cursor,
                    consumer.initialized, consumer.generation, sceneGeneration, consumer.worldId,
                    m_retentionPolicy.maxBatchRecords);
                const std::uint64_t pending = currentCursor > consumer.cursor
                    ? currentCursor - consumer.cursor : 0;
                const std::uint64_t lagFrames = consumer.pendingSinceFrame > 0 &&
                    m_frame >= consumer.pendingSinceFrame
                    ? m_frame - consumer.pendingSinceFrame : 0;
                if (!plan.fullResynchronization && pending > 0 &&
                    (pending > m_retentionPolicy.maxPendingChanges ||
                     lagFrames > m_retentionPolicy.maxLagFrames))
                {
                    plan.fullResynchronization = true;
                    plan.reason = SceneRuntimeSyncRecoveryReason::ConsumerLagExceeded;
                    plan.changes.changes.clear();
                    plan.changes.complete = true;
                    plan.changes.nextCursor = currentCursor;
                }
                needsSnapshot = needsSnapshot || (m_snapshotProvider && plan.fullResynchronization);
                plans.push_back(std::move(plan));
            }

            std::shared_ptr<const SceneRuntimeSyncSnapshot> snapshot;
            bool snapshotFailed = false;
            if (needsSnapshot)
            {
                const std::uint64_t boundary = world.GetChangeCursor();
                try
                {
                    auto payload = m_snapshotProvider(world);
                    if (!payload)
                        throw std::runtime_error("Snapshot provider returned an empty immutable payload.");
                    if (world.GetWorldId() != m_lastWorldId || world.GetChangeCursor() != boundary)
                        throw std::logic_error("World changed while its synchronization snapshot was being captured.");
                    snapshot = std::shared_ptr<const SceneRuntimeSyncSnapshot>(
                        new SceneRuntimeSyncSnapshot(sceneId, sceneGeneration, m_lastWorldId,
                            m_frame, boundary, std::move(payload)));
                }
                catch (const std::exception& error)
                {
                    snapshotFailed = true;
                    m_lastSnapshotFailure = error.what();
                }
                catch (...)
                {
                    snapshotFailed = true;
                    m_lastSnapshotFailure = "Snapshot provider failed with a non-standard exception.";
                }
                if (snapshotFailed)
                {
                    Increment(m_stats.snapshotFailures);
                    AppendLog("snapshot_failure", nullptr, m_lastSnapshotFailure);
                }
                else m_lastSnapshotFailure.clear();
            }

            for (std::size_t index = 0; index < m_consumers.size(); ++index)
            {
                auto& consumer = m_consumers[index];
                auto& plan = plans[index];
                std::unique_lock<std::recursive_mutex> callbackLock(consumer.subscriptionState->callbackMutex);
                if (!consumer.subscriptionState->active.load(std::memory_order_acquire)) continue;
                if (!plan.fullResynchronization && plan.changes.changes.empty())
                    continue;

                if (plan.fullResynchronization && m_snapshotProvider && snapshotFailed)
                {
                    RecordFailure(consumer, m_lastSnapshotFailure, SceneRuntimeSyncFailureKind::SnapshotFailure);
                    continue;
                }

                SceneRuntimeSyncContext context;
                context.sceneId = sceneId;
                context.sceneGeneration = sceneGeneration;
                context.frame = m_frame;
                context.fullResynchronization = plan.fullResynchronization;
                context.changes = std::move(plan.changes);
                context.journalEpoch = m_journalEpoch;
                const bool hasRange = !context.changes.changes.empty();
                const std::uint64_t firstSequence = hasRange ? context.changes.changes.front().sequence : 0;
                const std::uint64_t lastSequence = hasRange ? context.changes.changes.back().sequence : 0;
                if (consumer.pendingBatchId == 0 ||
                    consumer.pendingBatchJournalEpoch != context.journalEpoch ||
                    consumer.pendingBatchFirstSequence != firstSequence ||
                    consumer.pendingBatchLastSequence != lastSequence ||
                    consumer.pendingBatchBoundaryCursor != context.changes.nextCursor ||
                    consumer.pendingBatchHasSequenceRange != hasRange ||
                    consumer.pendingBatchFullResynchronization != plan.fullResynchronization)
                {
                    if (m_nextBatchId == 0 || m_nextBatchId == (std::numeric_limits<std::uint64_t>::max)())
                        throw std::overflow_error("Scene runtime synchronization batch ID space exhausted.");
                    consumer.pendingBatchId = m_nextBatchId++;
                    consumer.pendingBatchJournalEpoch = context.journalEpoch;
                    consumer.pendingBatchFirstSequence = firstSequence;
                    consumer.pendingBatchLastSequence = lastSequence;
                    consumer.pendingBatchBoundaryCursor = context.changes.nextCursor;
                    consumer.pendingBatchHasSequenceRange = hasRange;
                    consumer.pendingBatchFullResynchronization = plan.fullResynchronization;
                }
                context.batchId = consumer.pendingBatchId;
                context.firstSequence = firstSequence;
                context.lastSequence = lastSequence;
                context.hasSequenceRange = hasRange;
                context.recoveryReason = plan.reason;
                context.snapshot = plan.fullResynchronization ? snapshot : nullptr;
                context.cancellation = consumer.options.cancellation;
                if (consumer.options.timeout > Duration::zero())
                {
                    const auto deadlineNow = SceneRuntimeSyncDeadline::Clock::now();
                    const auto available = SceneRuntimeSyncDeadline::Clock::time_point::max() - deadlineNow;
                    if (consumer.options.timeout <
                        std::chrono::duration_cast<Duration>(available))
                        context.deadline.timePoint = deadlineNow +
                            std::chrono::duration_cast<SceneRuntimeSyncDeadline::Clock::duration>(
                                consumer.options.timeout);
                }

                const auto callbackStarted = std::chrono::steady_clock::now();
                if (context.cancellation.IsCancellationRequested())
                {
                    RecordFailure(consumer, "Consumer delivery was cancelled before callback execution.",
                        SceneRuntimeSyncFailureKind::Cancelled);
                    RecordDuration(consumer, Duration::zero());
                    continue;
                }
                if (context.deadline.IsExpired())
                {
                    RecordFailure(consumer, "Consumer deadline expired before callback execution.",
                        SceneRuntimeSyncFailureKind::DeadlineExceeded);
                    RecordDuration(consumer, Duration::zero());
                    continue;
                }

                const auto callback = consumer.subscriptionState->callback;
                if (!callback) continue;
                try
                {
                    (*callback)(world, context);
                    if (context.cancellation.IsCancellationRequested())
                    {
                        RecordFailure(consumer, "Consumer delivery was cancelled during callback execution.",
                            SceneRuntimeSyncFailureKind::Cancelled);
                    }
                    else if (context.deadline.IsExpired())
                    {
                        RecordFailure(consumer, "Consumer callback returned after its deadline.",
                            SceneRuntimeSyncFailureKind::DeadlineExceeded);
                    }
                    else
                    {
                    consumer.cursor = context.changes.nextCursor;
                    consumer.generation = sceneGeneration;
                    consumer.worldId = world.GetWorldId();
                    consumer.initialized = true;
                    consumer.healthy = true;
                    consumer.pendingBatchId = 0;
                    consumer.pendingBatchJournalEpoch = 0;
                    consumer.pendingBatchFirstSequence = 0;
                    consumer.pendingBatchLastSequence = 0;
                    consumer.pendingBatchBoundaryCursor = 0;
                    consumer.pendingBatchHasSequenceRange = false;
                    consumer.pendingBatchFullResynchronization = false;
                    consumer.lastSuccessfulFrame = m_frame;
                    consumer.pendingSinceFrame =
                        consumer.cursor < world.GetChangeCursor() ? m_frame : 0;
                    Increment(m_stats.deliveredBatches);
                    if (context.fullResynchronization)
                        AppendLog("full_resynchronization", &consumer,
                            RecoveryMessage(context.recoveryReason));
                    m_stats.deliveredChanges = SaturatingAdd(m_stats.deliveredChanges,
                        static_cast<std::uint64_t>(context.changes.changes.size()));
                    if (context.fullResynchronization) Increment(m_stats.fullResynchronizations);
                    }
                }
                catch (const SceneRuntimeSyncConsumerFailure& error)
                {
                    if (context.cancellation.IsCancellationRequested())
                        RecordFailure(consumer, "Consumer delivery was cancelled during callback execution.",
                            SceneRuntimeSyncFailureKind::Cancelled);
                    else if (context.deadline.IsExpired())
                        RecordFailure(consumer, "Consumer callback failed after its deadline.",
                            SceneRuntimeSyncFailureKind::DeadlineExceeded);
                    else
                        RecordFailure(consumer, error.what(), error.Kind());
                }
                catch (const std::exception& error)
                {
                    if (context.cancellation.IsCancellationRequested())
                        RecordFailure(consumer, "Consumer delivery was cancelled during callback execution.",
                            SceneRuntimeSyncFailureKind::Cancelled);
                    else if (context.deadline.IsExpired())
                        RecordFailure(consumer, "Consumer callback failed after its deadline.",
                            SceneRuntimeSyncFailureKind::DeadlineExceeded);
                    else
                        RecordFailure(consumer, error.what(), SceneRuntimeSyncFailureKind::ConsumerException);
                }
                catch (...)
                {
                    if (context.cancellation.IsCancellationRequested())
                        RecordFailure(consumer, "Consumer delivery was cancelled during callback execution.",
                            SceneRuntimeSyncFailureKind::Cancelled);
                    else if (context.deadline.IsExpired())
                        RecordFailure(consumer, "Consumer callback failed after its deadline.",
                            SceneRuntimeSyncFailureKind::DeadlineExceeded);
                    else
                        RecordFailure(consumer, "Consumer failed with a non-standard exception.",
                            SceneRuntimeSyncFailureKind::NonStandardException);
                }
                RecordDuration(consumer, std::chrono::duration_cast<Duration>(
                    std::chrono::steady_clock::now() - callbackStarted));
            }

            PruneClosedConsumers();
            UpdateJournalDiagnostics(world);
            // This coordinator is the sole journal fan-out owner. With no
            // consumers there is nothing to retain; a later registration starts
            // with a full snapshot and therefore does not need old journal rows.
            if (m_consumers.empty())
            {
                m_lastJournalCursor = world.GetChangeCursor();
                (void)world.AcknowledgeChangesThrough(m_lastJournalCursor);
                UpdateJournalDiagnostics(world);
                return;
            }

            std::uint64_t minimumAcknowledged = (std::numeric_limits<std::uint64_t>::max)();
            bool allConsumersOnGeneration = true;
            for (const auto& consumer : m_consumers)
            {
                if (!consumer.initialized || consumer.generation != sceneGeneration ||
                    consumer.worldId != world.GetWorldId())
                {
                    allConsumersOnGeneration = false;
                    break;
                }
                minimumAcknowledged = (std::min)(minimumAcknowledged, consumer.cursor);
            }
            if (allConsumersOnGeneration)
                (void)world.AcknowledgeChangesThrough(minimumAcknowledged);
            m_lastJournalCursor = world.GetChangeCursor();
            UpdateJournalDiagnostics(world);
        }

    private:
        struct ConsumerRecord
        {
            std::uint64_t id = 0;
            std::string name;
            SceneRuntimeSyncConsumerOptions options;
            std::shared_ptr<SubscriptionState> subscriptionState;
            std::uint64_t cursor = 0;
            std::uint64_t generation = 0;
            bool initialized = false;
            bool healthy = false;
            std::uint64_t retryCount = 0;
            std::uint64_t lastFailureFrame = 0;
            std::string lastFailure;
            SceneRuntimeSyncFailureKind lastFailureKind = SceneRuntimeSyncFailureKind::None;
            std::uint64_t lastDurationNanoseconds = 0;
            std::uint64_t maxDurationNanoseconds = 0;
            std::uint64_t slowCallCount = 0;
            std::uint64_t lastSlowFrame = 0;
            bool exceededBudgetLastCall = false;
            std::uint64_t worldId = 0;
            std::uint64_t lastSuccessfulFrame = 0;
            std::uint64_t pendingSinceFrame = 0;
            std::uint64_t pendingBatchId = 0;
            std::uint64_t pendingBatchJournalEpoch = 0;
            std::uint64_t pendingBatchFirstSequence = 0;
            std::uint64_t pendingBatchLastSequence = 0;
            std::uint64_t pendingBatchBoundaryCursor = 0;
            bool pendingBatchHasSequenceRange = false;
            bool pendingBatchFullResynchronization = false;
        };

        std::vector<ConsumerRecord> m_consumers;
        std::vector<SceneRuntimeSyncLogEntry> m_recentLogs;
        SnapshotProvider m_snapshotProvider;
        SceneRuntimeSyncRetentionPolicy m_retentionPolicy{};
        Duration m_slowConsumerBudget = DefaultSlowConsumerBudget;
        std::uint64_t m_nextConsumerId = 1;
        std::uint64_t m_nextBatchId = 1;
        std::uint64_t m_journalEpoch = 0;
        std::uint64_t m_journalEpochWorldId = 0;
        std::uint64_t m_journalEpochCursor = 0;
        std::uint64_t m_frame = 0;
        std::thread::id m_ownerThread{};
        bool m_dispatching = false;
        SceneRuntimeSyncStats m_stats{};
        std::string m_lastSceneId;
        std::uint64_t m_lastSceneGeneration = 0;
        std::uint64_t m_lastWorldId = 0;
        std::uint64_t m_lastJournalCursor = 0;
        std::string m_lastSnapshotFailure;
        std::size_t m_lastJournalRetainedRecords = 0;
        std::uint64_t m_lastJournalOldestCursor = 0;
        std::uint64_t m_lastJournalDroppedRecords = 0;
        std::uint64_t m_droppedLogEntries = 0;
        std::uint64_t m_observedJournalDroppedRecords = 0;

        [[nodiscard]] std::size_t ActiveConsumerCount() const noexcept
        {
            std::size_t count = 0;
            for (const auto& consumer : m_consumers)
                if (consumer.subscriptionState->active.load(std::memory_order_acquire)) ++count;
            return count;
        }

        void PruneClosedConsumers()
        {
            m_consumers.erase(std::remove_if(m_consumers.begin(), m_consumers.end(),
                [](const ConsumerRecord& consumer)
                {
                    return !consumer.subscriptionState->active.load(std::memory_order_acquire);
                }), m_consumers.end());
        }

        static void Increment(std::uint64_t& value) noexcept
        {
            if (value != (std::numeric_limits<std::uint64_t>::max)()) ++value;
        }

        void UpdateJournalEpoch(const World& world)
        {
            const std::uint64_t worldId = world.GetWorldId();
            const std::uint64_t cursor = world.GetChangeCursor();
            if (m_journalEpoch == 0) m_journalEpoch = 1;
            else if (worldId != m_journalEpochWorldId || cursor < m_journalEpochCursor)
            {
                if (m_journalEpoch == (std::numeric_limits<std::uint64_t>::max)())
                    throw std::overflow_error("Scene runtime synchronization journal epoch space exhausted.");
                ++m_journalEpoch;
            }
            m_journalEpochWorldId = worldId;
            m_journalEpochCursor = cursor;
        }

        static std::uint64_t SaturatingAdd(std::uint64_t left, std::uint64_t right) noexcept
        {
            const auto maximum = (std::numeric_limits<std::uint64_t>::max)();
            return right > maximum - left ? maximum : left + right;
        }

        void RecordDuration(ConsumerRecord& consumer, Duration duration)
        {
            const auto nonNegative = (std::max)(duration, Duration::zero());
            const auto elapsed = static_cast<std::uint64_t>(nonNegative.count());
            consumer.lastDurationNanoseconds = elapsed;
            consumer.maxDurationNanoseconds = (std::max)(consumer.maxDurationNanoseconds, elapsed);
            m_stats.totalConsumerDurationNanoseconds = SaturatingAdd(
                m_stats.totalConsumerDurationNanoseconds, elapsed);
            m_stats.maxConsumerDurationNanoseconds = (std::max)(
                m_stats.maxConsumerDurationNanoseconds, elapsed);
            consumer.exceededBudgetLastCall = nonNegative > m_slowConsumerBudget;
            if (consumer.exceededBudgetLastCall)
            {
                Increment(consumer.slowCallCount);
                consumer.lastSlowFrame = m_frame;
                Increment(m_stats.slowConsumerCalls);
                AppendLog("slow_consumer", &consumer,
                    "Consumer callback exceeded the configured soft duration budget.");
            }
        }

        void RecordFailure(ConsumerRecord& consumer, const std::string& reason,
            SceneRuntimeSyncFailureKind kind = SceneRuntimeSyncFailureKind::RetryableFailure)
        {
            Increment(m_stats.consumerFailures);
            switch (kind)
            {
            case SceneRuntimeSyncFailureKind::Cancelled:
                Increment(m_stats.cancelledDeliveries);
                break;
            case SceneRuntimeSyncFailureKind::DeadlineExceeded:
                Increment(m_stats.deadlineExceededDeliveries);
                break;
            case SceneRuntimeSyncFailureKind::PermanentFailure:
                Increment(m_stats.permanentConsumerFailures);
                break;
            case SceneRuntimeSyncFailureKind::RetryableFailure:
            case SceneRuntimeSyncFailureKind::ConsumerException:
            case SceneRuntimeSyncFailureKind::NonStandardException:
                Increment(m_stats.retryableConsumerFailures);
                break;
            default:
                break;
            }
            Increment(m_stats.consumerRetries);
            Increment(consumer.retryCount);
            consumer.lastFailureFrame = m_frame;
            consumer.lastFailureKind = kind;
            consumer.healthy = false;
            consumer.exceededBudgetLastCall = false;
            consumer.lastFailure = reason.empty()
                ? "Synchronization failed without an error message."
                : reason.substr(0, MaxDiagnosticMessageLength);
            AppendLog("consumer_failure", &consumer, consumer.lastFailure);
        }

        static const char* RecoveryMessage(SceneRuntimeSyncRecoveryReason reason) noexcept
        {
            switch (reason)
            {
            case SceneRuntimeSyncRecoveryReason::InitialRegistration: return "initial registration";
            case SceneRuntimeSyncRecoveryReason::SceneGenerationChanged: return "scene generation changed";
            case SceneRuntimeSyncRecoveryReason::WorldIdentityChanged: return "world identity changed";
            case SceneRuntimeSyncRecoveryReason::JournalGap: return "journal retention gap";
            case SceneRuntimeSyncRecoveryReason::ConsumerLagExceeded: return "consumer lag threshold exceeded";
            default: return "unspecified recovery";
            }
        }

        void AppendLog(const char* event, const ConsumerRecord* consumer, const std::string& message)
        {
            SceneRuntimeSyncLogEntry entry;
            entry.frame = m_frame;
            entry.consumerId = consumer ? consumer->id : 0;
            if (consumer) entry.consumerName = consumer->name.substr(0, MaxDiagnosticMessageLength);
            entry.event = event;
            entry.message = message.substr(0, MaxDiagnosticMessageLength);
            if (m_recentLogs.size() == MaxDiagnosticEntries)
            {
                m_recentLogs.erase(m_recentLogs.begin());
                Increment(m_droppedLogEntries);
            }
            m_recentLogs.push_back(std::move(entry));
        }

        void UpdateJournalDiagnostics(const World& world)
        {
            m_lastJournalRetainedRecords = world.GetRetainedChangeCount();
            m_lastJournalOldestCursor = world.GetOldestChangeCursor();
            m_lastJournalDroppedRecords = world.GetDroppedChangeCount();
            m_stats.journalRetainedRecords = m_lastJournalRetainedRecords;
            m_stats.journalDroppedRecords = m_lastJournalDroppedRecords;
            if (m_lastJournalDroppedRecords > m_observedJournalDroppedRecords)
            {
                AppendLog("journal_overflow", nullptr,
                    "World change journal discarded records beyond its fixed retention capacity.");
                m_observedJournalDroppedRecords = m_lastJournalDroppedRecords;
            }
        }

        void EnsureManagementAllowed() const
        {
            if (m_dispatching)
                throw std::logic_error("Scene runtime consumers cannot be changed during synchronization.");
            if (m_ownerThread != std::thread::id{} && m_ownerThread != std::this_thread::get_id())
                throw std::logic_error("Scene runtime synchronization must be managed by its owner thread.");
        }
    };
}
