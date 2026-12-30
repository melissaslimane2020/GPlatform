#include "GPlatform/Scene/SceneRuntimeSynchronization.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace GPlatform::Scene;

int main()
{
    // The journal never grows beyond its hard record ceiling, even when a
    // consumer stops acknowledging changes indefinitely.
    World boundedJournal;
    for (std::size_t i = 0; i < World::MaxChangeJournalRecords + 17; ++i)
        (void)boundedJournal.CreateEntity("bounded-journal");
    if (boundedJournal.GetRetainedChangeCount() != World::MaxChangeJournalRecords ||
        boundedJournal.GetDroppedChangeCount() != 17 ||
        boundedJournal.ReadChangesSince(0).complete)
        return 20;
    const auto boundedTail = boundedJournal.ReadChangesSince(
        boundedJournal.GetChangeCursor() - 2, 1);
    if (!boundedTail.complete || boundedTail.changes.size() != 1 ||
        boundedTail.nextCursor != boundedJournal.GetChangeCursor() - 1)
        return 21;
    World movedJournal(std::move(boundedJournal));
    if (movedJournal.GetDroppedChangeCount() != 17 ||
        movedJournal.GetRetainedChangeCount() != World::MaxChangeJournalRecords ||
        boundedJournal.GetDroppedChangeCount() != 0)
        return 25;
    World assignedJournal;
    assignedJournal = std::move(movedJournal);
    if (assignedJournal.GetDroppedChangeCount() != 17 ||
        assignedJournal.GetRetainedChangeCount() != World::MaxChangeJournalRecords ||
        movedJournal.GetDroppedChangeCount() != 0)
        return 26;

    // World identity is part of the consumer version contract even when a
    // caller accidentally reuses the same scene generation for another World.
    World previousWorld;
    World replacementWorld;
    const auto identityRecovery = SceneRuntimeSyncRecovery::Prepare(
        replacementWorld, 0, true, 12, 12, previousWorld.GetWorldId());
    if (!identityRecovery.fullResynchronization ||
        identityRecovery.reason != SceneRuntimeSyncRecoveryReason::WorldIdentityChanged)
        return 16;
    SceneManager scenes;
    Scene& firstScene = scenes.NewScene(L"Runtime Sync Test");
    SystemScheduler scheduler;
    SceneRuntimeSynchronization synchronization;

    std::vector<SceneRuntimeSyncContext> received;
    int retryAttempts = 0;
    int retryDeliveries = 0;
    std::vector<std::uint64_t> retryBatchIds;
    int snapshotCaptures = 0;
    bool consumersShareSnapshot = false;

    synchronization.SetSnapshotProvider(
        [&snapshotCaptures](const World& world) -> SceneRuntimeSyncSnapshot::Payload
        {
            ++snapshotCaptures;
            return std::make_shared<const std::vector<Entity>>(world.GetEntities());
        });

    (void)synchronization.RegisterConsumer("test-recorder",
        [&received](const World&, const SceneRuntimeSyncContext& context)
        {
            received.push_back(context);
        });
    (void)synchronization.RegisterConsumer("retry-consumer",
        [&retryAttempts, &retryDeliveries, &received, &consumersShareSnapshot, &retryBatchIds]
        (const World&, const SceneRuntimeSyncContext& context)
        {
            retryBatchIds.push_back(context.batchId);
            if (context.fullResynchronization && !received.empty())
                consumersShareSnapshot = context.snapshot == received.back().snapshot;
            if (!context.fullResynchronization && retryAttempts++ == 0)
                throw std::runtime_error("intentional consumer failure");
            ++retryDeliveries;
        });

    const auto token = synchronization.RegisterWith(scheduler, scenes);
    if (token == 0) return 1;

    scheduler.Update(firstScene.world, 1.0f / 60.0f);
    if (received.size() != 1 || !received.back().fullResynchronization ||
        received.back().sceneGeneration != scenes.GetGeneration())
        return 2;
    if (!received.back().snapshot ||
        received.back().snapshot->SceneId() != firstScene.id ||
        received.back().snapshot->SceneGeneration() != scenes.GetGeneration() ||
        received.back().snapshot->WorldId() != firstScene.world.GetWorldId() ||
        received.back().snapshot->JournalCursor() != received.back().changes.nextCursor ||
        !received.back().snapshot->PayloadAs<std::vector<Entity>>() ||
        snapshotCaptures != 1 || !consumersShareSnapshot)
        return 3;

    const EntityId entity = firstScene.world.CreateEntity("runtime-change");
    auto& transform = firstScene.world.AddComponent<TransformComponent>(entity);
    transform.position[0] = 3.0f;
    firstScene.world.MarkComponentChanged<TransformComponent>(entity);
    scheduler.Update(firstScene.world, 1.0f / 60.0f);
    if (received.size() != 2 || received.back().fullResynchronization ||
        received.back().snapshot ||
        received.back().changes.changes.empty() ||
        std::none_of(received.back().changes.changes.begin(), received.back().changes.changes.end(),
            [](const WorldChangeRecord& change)
            {
                return change.kind == WorldChangeKind::ComponentUpdated &&
                    change.component == std::type_index(typeid(TransformComponent));
            }))
        return 4;
    if (retryAttempts != 1 || retryDeliveries != 1) return 5;

    // A failed consumer keeps its own cursor and receives the unacknowledged
    // journal batch again; the other consumer has already advanced independently.
    scheduler.Update(firstScene.world, 1.0f / 60.0f);
    if (received.size() != 2 || retryAttempts != 2 || retryDeliveries != 2) return 6;
    if (retryBatchIds.size() != 3 || retryBatchIds[0] == 0 || retryBatchIds[1] == 0 ||
        retryBatchIds[1] != retryBatchIds[2] || retryBatchIds[0] == retryBatchIds[1]) return 29;
    if (received[1].batchId == 0 || received[1].journalEpoch == 0 ||
        !received[1].hasSequenceRange || received[1].firstSequence == 0 ||
        received[1].firstSequence > received[1].lastSequence ||
        received[1].lastSequence != received[1].changes.nextCursor) return 30;
    if (received[0].batchId == 0 || received[0].hasSequenceRange ||
        received[0].journalEpoch != received[1].journalEpoch) return 31;

    Scene& secondScene = scenes.NewScene(L"Replacement Scene");
    scheduler.Update(secondScene.world, 1.0f / 60.0f);
    if (received.size() != 3 || !received.back().fullResynchronization ||
        received.back().journalEpoch == received[1].journalEpoch || received.back().hasSequenceRange ||
        received.back().recoveryReason != SceneRuntimeSyncRecoveryReason::SceneGenerationChanged ||
        !received.back().snapshot ||
        received.back().sceneId != secondScene.id ||
        received.back().sceneGeneration != scenes.GetGeneration() ||
        snapshotCaptures != 2)
        return 7;

    const auto stats = synchronization.Stats();
    if (stats.frames != 4 || stats.fullResynchronizations != 4 ||
        stats.consumerFailures != 1 || stats.consumerRetries != 1 ||
        stats.snapshotFailures != 0 || stats.consumers != 2 ||
        stats.retryableConsumerFailures != 1)
        return 8;

    const auto diagnostics = synchronization.Diagnostics();
    if (diagnostics.consumers.size() != 2 ||
        diagnostics.consumers[1].name != "retry-consumer" ||
        diagnostics.consumers[1].retryCount != 1 ||
        !diagnostics.consumers[1].healthy ||
        diagnostics.consumers[1].lastFailure.empty() ||
        diagnostics.consumers[1].lastFailureKind != SceneRuntimeSynchronization::FailureKind::ConsumerException ||
        diagnostics.worldId != secondScene.world.GetWorldId())
        return 9;

    if (!synchronization.UnregisterFrom(scheduler)) return 10;

    // A failed snapshot capture must not acknowledge the generation. The next
    // frame retries the full snapshot and only then advances the consumer cursor.
    SceneManager recoveryScenes;
    Scene& recoveryScene = recoveryScenes.NewScene(L"Snapshot Recovery");
    SystemScheduler recoveryScheduler;
    SceneRuntimeSynchronization recovery;
    int providerAttempts = 0;
    int recoveredDeliveries = 0;
    recovery.SetSnapshotProvider([&providerAttempts](const World& world)
        -> SceneRuntimeSyncSnapshot::Payload
    {
        if (providerAttempts++ == 0)
            throw std::runtime_error("intentional snapshot failure");
        return std::make_shared<const std::vector<Entity>>(world.GetEntities());
    });
    (void)recovery.RegisterConsumer("snapshot-recovery",
        [&recoveredDeliveries](const World&, const SceneRuntimeSyncContext& context)
        {
            if (context.fullResynchronization && context.snapshot) ++recoveredDeliveries;
        });
    (void)recovery.RegisterWith(recoveryScheduler, recoveryScenes);
    recoveryScheduler.Update(recoveryScene.world, 1.0f / 60.0f);
    if (recoveredDeliveries != 0 || recovery.Stats().snapshotFailures != 1) return 11;
    recoveryScheduler.Update(recoveryScene.world, 1.0f / 60.0f);
    if (recoveredDeliveries != 1 || recovery.Stats().consumerRetries != 1) return 12;
    if (!recovery.UnregisterFrom(recoveryScheduler)) return 13;

    // With no consumers the coordinator owns and can release the whole journal.
    // A later consumer is initialized by a full snapshot, not stale journal rows.
    SceneManager emptyScenes;
    Scene& emptyScene = emptyScenes.NewScene(L"Empty Consumer Set");
    SystemScheduler emptyScheduler;
    SceneRuntimeSynchronization empty;
    (void)empty.RegisterWith(emptyScheduler, emptyScenes);
    (void)emptyScene.world.CreateEntity("unobserved");
    emptyScheduler.Update(emptyScene.world, 1.0f / 60.0f);
    if (emptyScene.world.ReadChangesSince(0).complete) return 14;
    if (!empty.UnregisterFrom(emptyScheduler)) return 15;

    // A failed consumer beyond the configured backlog limit receives a fresh
    // snapshot instead of retaining an unbounded replay backlog.
    SceneManager lagScenes;
    Scene& lagScene = lagScenes.NewScene(L"Consumer Lag Recovery");
    SystemScheduler lagScheduler;
    SceneRuntimeSynchronization lagSync;
    SceneRuntimeSynchronization::RetentionPolicy lagPolicy;
    lagPolicy.maxBatchRecords = 2;
    lagPolicy.maxLagFrames = 2;
    lagPolicy.maxPendingChanges = 2;
    lagSync.SetRetentionPolicy(lagPolicy);
    lagSync.SetSnapshotProvider([](const World& world)
        -> SceneRuntimeSyncSnapshot::Payload
    {
        return std::make_shared<const std::vector<Entity>>(world.GetEntities());
    });
    int lagRecoveries = 0;
    (void)lagSync.RegisterConsumer("lagging-consumer",
        [&lagRecoveries](const World&, const SceneRuntimeSyncContext& context)
        {
            if (context.fullResynchronization && context.recoveryReason ==
                SceneRuntimeSyncRecoveryReason::ConsumerLagExceeded)
            {
                if (!context.snapshot) throw std::runtime_error("lag recovery snapshot missing");
                ++lagRecoveries;
                return;
            }
            if (!context.fullResynchronization)
                throw std::runtime_error("intentional lagging consumer failure");
        });
    (void)lagSync.RegisterWith(lagScheduler, lagScenes);
    lagScheduler.Update(lagScene.world, 1.0f / 60.0f);
    // Idle frames must not count as consumer lag before there is pending work.
    for (int i = 0; i < 4; ++i)
        lagScheduler.Update(lagScene.world, 1.0f / 60.0f);
    for (int i = 0; i < 4; ++i)
    {
        (void)lagScene.world.CreateEntity("lag-overflow");
        lagScheduler.Update(lagScene.world, 1.0f / 60.0f);
    }
    const auto lagDiagnostics = lagSync.Diagnostics();
    if (lagRecoveries == 0 || lagDiagnostics.consumers.size() != 1 ||
        lagDiagnostics.consumers[0].retryCount == 0 ||
        lagDiagnostics.recentLogs.empty() ||
        lagDiagnostics.journalRetainedRecords > World::MaxChangeJournalRecords)
        return 22;
    if (!lagSync.UnregisterFrom(lagScheduler)) return 23;

    // Slow-consumer policy is a soft budget: measure and report every overrun,
    // but preserve synchronous ordered delivery and never drop the journal batch.
    SceneManager slowScenes;
    Scene& slowScene = slowScenes.NewScene(L"Slow Consumer Policy");
    SystemScheduler slowScheduler;
    SceneRuntimeSynchronization slow;
    slow.SetSlowConsumerBudget(std::chrono::milliseconds(1));
    int slowDeliveries = 0;
    (void)slow.RegisterConsumer("slow-consumer",
        [&slowDeliveries](const World&, const SceneRuntimeSyncContext&)
        {
            ++slowDeliveries;
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        });
    (void)slow.RegisterWith(slowScheduler, slowScenes);
    slowScheduler.Update(slowScene.world, 1.0f / 60.0f);
    const auto slowDiagnostics = slow.Diagnostics();
    if (slowDeliveries != 1 || slow.Stats().slowConsumerCalls != 1 ||
        slowDiagnostics.consumers.size() != 1 ||
        !slowDiagnostics.consumers[0].exceededBudgetLastCall ||
        slowDiagnostics.consumers[0].slowCallCount != 1 ||
        slowDiagnostics.consumers[0].lastSlowFrame != slowDiagnostics.frame ||
        slowDiagnostics.consumers[0].lastDurationNanoseconds < 1'000'000 ||
        slowDiagnostics.consumers[0].maxDurationNanoseconds < 1'000'000)
        return 17;
    (void)slowScene.world.CreateEntity("slow-consumer-follow-up");
    slowScheduler.Update(slowScene.world, 1.0f / 60.0f);
    const auto slowStats = slow.Stats();
    if (slowDeliveries != 2 || slowStats.slowConsumerCalls != 2 ||
        slowStats.totalConsumerDurationNanoseconds < 2'000'000 ||
        slowStats.maxConsumerDurationNanoseconds < 1'000'000 ||
        slow.Diagnostics().consumers[0].lastDurationNanoseconds < 1'000'000)
        return 18;
    if (!slow.UnregisterFrom(slowScheduler)) return 19;

    if (slow.Diagnostics().recentLogs.empty()) return 24;

    // Diagnostic history is a ring with a fixed upper bound, even under a
    // sustained callback-failure storm.
    SceneManager logScenes;
    Scene& logScene = logScenes.NewScene(L"Bounded Diagnostic Log");
    SystemScheduler logScheduler;
    SceneRuntimeSynchronization logSync;
    (void)logSync.RegisterConsumer("failing-log-consumer",
        [](const World&, const SceneRuntimeSyncContext&)
        {
            throw std::runtime_error("repeated bounded-log failure");
        });
    (void)logSync.RegisterWith(logScheduler, logScenes);
    for (int i = 0; i < 160; ++i)
        logScheduler.Update(logScene.world, 1.0f / 60.0f);
    const auto boundedLogs = logSync.Diagnostics();
    if (boundedLogs.recentLogs.size() != 128 || boundedLogs.droppedLogEntries == 0)
        return 27;
    if (!logSync.UnregisterFrom(logScheduler)) return 28;

    // Cancellation is checked before invoking a callback and leaves its
    // acknowledgement cursor untouched for a later retry or unregister.
    SceneManager cancelledScenes;
    Scene& cancelledScene = cancelledScenes.NewScene(L"Cancelled Consumer");
    SystemScheduler cancelledScheduler;
    SceneRuntimeSynchronization cancelledSync;
    SceneRuntimeSynchronization::CancellationSource cancellationSource;
    SceneRuntimeSynchronization::ConsumerOptions cancelledOptions;
    cancelledOptions.cancellation = cancellationSource.Token();
    cancellationSource.Cancel();
    int cancelledCalls = 0;
    (void)cancelledSync.RegisterConsumer("cancelled-consumer",
        [&cancelledCalls](const World&, const SceneRuntimeSyncContext&)
        {
            ++cancelledCalls;
        }, cancelledOptions);
    (void)cancelledSync.RegisterWith(cancelledScheduler, cancelledScenes);
    cancelledScheduler.Update(cancelledScene.world, 1.0f / 60.0f);
    const auto cancelledDiagnostics = cancelledSync.Diagnostics();
    if (cancelledCalls != 0 || cancelledSync.Stats().cancelledDeliveries != 1 ||
        cancelledDiagnostics.consumers.size() != 1 ||
        cancelledDiagnostics.consumers[0].lastFailureKind !=
            SceneRuntimeSynchronization::FailureKind::Cancelled ||
        cancelledDiagnostics.consumers[0].initialized)
        return 32;
    cancellationSource.Reset();
    if (cancelledOptions.cancellation.IsCancellationRequested()) return 38;
    if (!cancelledSync.UnregisterFrom(cancelledScheduler)) return 33;

    // Deadlines are cooperative for synchronous callbacks: a callback can
    // inspect its deadline, and a callback that returns late is not acknowledged.
    SceneManager deadlineScenes;
    Scene& deadlineScene = deadlineScenes.NewScene(L"Deadline Consumer");
    SystemScheduler deadlineScheduler;
    SceneRuntimeSynchronization deadlineSync;
    SceneRuntimeSynchronization::ConsumerOptions deadlineOptions;
    deadlineOptions.timeout = std::chrono::milliseconds(1);
    int deadlineCalls = 0;
    bool deadlineWasVisible = false;
    (void)deadlineSync.RegisterConsumer("deadline-consumer",
        [&deadlineCalls, &deadlineWasVisible](const World&, const SceneRuntimeSyncContext& context)
        {
            ++deadlineCalls;
            deadlineWasVisible = context.deadline.IsSet();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }, deadlineOptions);
    (void)deadlineSync.RegisterWith(deadlineScheduler, deadlineScenes);
    deadlineScheduler.Update(deadlineScene.world, 1.0f / 60.0f);
    const auto deadlineDiagnostics = deadlineSync.Diagnostics();
    if (deadlineCalls != 1 || !deadlineWasVisible ||
        deadlineSync.Stats().deadlineExceededDeliveries != 1 ||
        deadlineDiagnostics.consumers.size() != 1 ||
        deadlineDiagnostics.consumers[0].lastFailureKind !=
            SceneRuntimeSynchronization::FailureKind::DeadlineExceeded ||
        deadlineDiagnostics.consumers[0].initialized)
        return 34;
    if (!deadlineSync.UnregisterFrom(deadlineScheduler)) return 35;

    // Typed failures preserve retryable/permanent classification independently
    // of exception text and retain the unacknowledged delivery.
    SceneManager typedFailureScenes;
    Scene& typedFailureScene = typedFailureScenes.NewScene(L"Typed Consumer Failure");
    SystemScheduler typedFailureScheduler;
    SceneRuntimeSynchronization typedFailureSync;
    (void)typedFailureSync.RegisterConsumer("permanent-failure-consumer",
        [](const World&, const SceneRuntimeSyncContext&)
        {
            throw SceneRuntimeSyncConsumerFailure(
                SceneRuntimeSynchronization::FailureKind::PermanentFailure,
                "consumer rejected an unsupported payload");
        });
    (void)typedFailureSync.RegisterWith(typedFailureScheduler, typedFailureScenes);
    typedFailureScheduler.Update(typedFailureScene.world, 1.0f / 60.0f);
    const auto typedFailureDiagnostics = typedFailureSync.Diagnostics();
    if (typedFailureSync.Stats().permanentConsumerFailures != 1 ||
        typedFailureDiagnostics.consumers.size() != 1 ||
        typedFailureDiagnostics.consumers[0].lastFailureKind !=
            SceneRuntimeSynchronization::FailureKind::PermanentFailure ||
        typedFailureDiagnostics.consumers[0].healthy)
        return 36;
    if (!typedFailureSync.UnregisterFrom(typedFailureScheduler)) return 37;

    // Scoped subscriptions unregister on destruction and can be closed from
    // a non-owner thread without touching dispatcher-owned containers.
    SceneManager scopedScenes;
    Scene& scopedScene = scopedScenes.NewScene(L"Scoped Subscription");
    SystemScheduler scopedScheduler;
    SceneRuntimeSynchronization scopedSync;
    int scopedCalls = 0;
    {
        auto subscription = scopedSync.Subscribe("scoped-consumer",
            [&scopedCalls](const World&, const SceneRuntimeSyncContext&) { ++scopedCalls; });
        if (!subscription.IsOpen() || subscription.Id() == 0) return 39;
        scopedScheduler.Update(scopedScene.world, 1.0f / 60.0f);
        if (scopedCalls != 1 || scopedSync.Stats().consumers != 1) return 40;
        std::thread closer([&subscription] { subscription.Close(); });
        closer.join();
        if (subscription.IsOpen()) return 41;
    }
    scopedScheduler.Update(scopedScene.world, 1.0f / 60.0f);
    if (scopedCalls != 1 || scopedSync.Stats().consumers != 0 ||
        !scopedSync.Diagnostics().consumers.empty()) return 42;

    // Destruction is an idempotent close, and a closed registration releases
    // its capacity before a replacement subscription is created.
    {
        auto temporary = scopedSync.Subscribe("temporary-consumer",
            [](const World&, const SceneRuntimeSyncContext&) {});
        if (!temporary) return 43;
    }
    if (scopedSync.Stats().consumers != 0) return 44;
    auto replacement = scopedSync.Subscribe("replacement-consumer",
        [](const World&, const SceneRuntimeSyncContext&) {});
    if (!replacement || scopedSync.Stats().consumers != 1) return 45;
    replacement.Close();
    replacement.Close();
    if (scopedSync.Stats().consumers != 0) return 46;
    auto concurrentClose = scopedSync.Subscribe("concurrent-close",
        [](const World&, const SceneRuntimeSyncContext&) {});
    std::thread firstCloser([&] { concurrentClose.Close(); });
    std::thread secondCloser([&] { concurrentClose.Close(); });
    firstCloser.join();
    secondCloser.join();
    if (concurrentClose.IsOpen() || scopedSync.Stats().consumers != 0) return 50;

    // Closing from another thread waits for an in-flight callback. The
    // callback gate prevents a second invocation after Close returns.
    SceneManager inFlightScenes;
    Scene& inFlightScene = inFlightScenes.NewScene(L"In-flight Subscription Close");
    SystemScheduler inFlightScheduler;
    SceneRuntimeSynchronization inFlightSync;
    std::mutex callbackMutex;
    std::condition_variable callbackCondition;
    bool callbackEntered = false;
    bool releaseCallback = false;
    bool runSecondDispatch = false;
    int inFlightCalls = 0;
    auto inFlightSubscription = inFlightSync.Subscribe("in-flight-consumer",
        [&](const World&, const SceneRuntimeSyncContext&)
        {
            ++inFlightCalls;
            std::unique_lock<std::mutex> lock(callbackMutex);
            callbackEntered = true;
            callbackCondition.notify_all();
            callbackCondition.wait(lock, [&] { return releaseCallback; });
        });
    std::thread dispatchThread([&]
    {
        inFlightScheduler.Update(inFlightScene.world, 1.0f / 60.0f);
        std::unique_lock<std::mutex> lock(callbackMutex);
        callbackCondition.wait(lock, [&] { return runSecondDispatch; });
        lock.unlock();
        inFlightScheduler.Update(inFlightScene.world, 1.0f / 60.0f);
    });
    {
        std::unique_lock<std::mutex> lock(callbackMutex);
        callbackCondition.wait(lock, [&] { return callbackEntered; });
    }
    std::thread callbackReleaser([&]
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        {
            std::lock_guard<std::mutex> lock(callbackMutex);
            releaseCallback = true;
        }
        callbackCondition.notify_all();
    });
    inFlightSubscription.Close();
    callbackReleaser.join();
    {
        std::lock_guard<std::mutex> lock(callbackMutex);
        runSecondDispatch = true;
    }
    callbackCondition.notify_all();
    dispatchThread.join();
    if (inFlightCalls != 1 || inFlightSubscription.IsOpen() ||
        inFlightSync.Stats().consumers != 0) return 47;

    // Close also releases callback captures immediately rather than retaining
    // them until the next dispatch frame.
    std::weak_ptr<int> capturedLifetime;
    {
        auto lifetime = std::make_shared<int>(7);
        capturedLifetime = lifetime;
        auto captureSubscription = scopedSync.Subscribe("capture-release",
            [lifetime](const World&, const SceneRuntimeSyncContext&) {});
        lifetime.reset();
        captureSubscription.Close();
    }
    if (!capturedLifetime.expired()) return 48;

    // A callback may close its own handle. Dispatch keeps a local shared
    // callback target so clearing the registered target cannot destroy the
    // callable while its operator() is still executing.
    SceneManager selfCloseScenes;
    Scene& selfCloseScene = selfCloseScenes.NewScene(L"Self-closing Subscription");
    SystemScheduler selfCloseScheduler;
    SceneRuntimeSynchronization selfCloseSync;
    int selfCloseCalls = 0;
    SceneRuntimeSynchronization::Subscription selfCloseSubscription;
    selfCloseSubscription = selfCloseSync.Subscribe("self-close-consumer",
        [&](const World&, const SceneRuntimeSyncContext&)
        {
            ++selfCloseCalls;
            selfCloseSubscription.Close();
        });
    selfCloseScheduler.Update(selfCloseScene.world, 1.0f / 60.0f);
    if (selfCloseCalls != 1 || selfCloseSubscription.IsOpen() ||
        selfCloseSync.Stats().consumers != 0) return 49;


    // Deterministic property sweep: bounded reads must preserve contiguous,
    // strictly increasing journal sequences and advance exactly to their tail.
    World propertyWorld;
    std::uint64_t propertyCursor = 0;
    std::uint64_t propertyLastSequence = 0;
    constexpr std::size_t propertyMutations = 257;
    for (std::size_t i = 0; i < propertyMutations; ++i)
        (void)propertyWorld.CreateEntity("property-" + std::to_string(i));
    std::size_t propertyRecords = 0;
    while (propertyCursor < propertyWorld.GetChangeCursor())
    {
        const auto batch = propertyWorld.ReadChangesSince(propertyCursor, 7);
        if (!batch.complete || batch.changes.empty() || batch.changes.size() > 7)
            return 51;
        for (const auto& change : batch.changes)
        {
            if (change.sequence != propertyLastSequence + 1 ||
                change.sequence <= propertyCursor)
                return 52;
            propertyLastSequence = change.sequence;
            ++propertyRecords;
        }
        if (batch.nextCursor != propertyLastSequence ||
            batch.nextCursor <= propertyCursor)
            return 53;
        propertyCursor = batch.nextCursor;
    }
    if (propertyRecords != propertyMutations ||
        propertyCursor != propertyWorld.GetChangeCursor() ||
        propertyWorld.ReadChangesSince(propertyCursor).changes.size() != 0)
        return 54;

    // Sustained fan-out stress: every consumer independently receives every
    // committed mutation in frame order, without duplicate or regressing cursors.
    SceneManager stressScenes;
    Scene& stressScene = stressScenes.NewScene(L"Synchronization Stress Fan-out");
    SystemScheduler stressScheduler;
    SceneRuntimeSynchronization stressSync;
    constexpr std::size_t stressConsumers = 8;
    constexpr std::size_t stressMutations = 300;
    std::vector<std::size_t> stressDeliveries(stressConsumers, 0);
    std::vector<std::uint64_t> stressCursors(stressConsumers, 0);
    std::vector<std::uint64_t> stressFrames(stressConsumers, 0);
    bool stressOrderValid = true;
    for (std::size_t i = 0; i < stressConsumers; ++i)
    {
        const auto name = "stress-consumer-" + std::to_string(i);
        (void)stressSync.RegisterConsumer(name,
            [&, i](const World&, const SceneRuntimeSyncContext& context)
            {
                if (context.frame <= stressFrames[i]) stressOrderValid = false;
                stressFrames[i] = context.frame;
                if (context.fullResynchronization)
                {
                    if (stressDeliveries[i] != 0) stressOrderValid = false;
                }
                else
                {
                    if (context.changes.changes.empty() ||
                        context.changes.nextCursor <= stressCursors[i])
                        stressOrderValid = false;
                    for (const auto& change : context.changes.changes)
                    {
                        if (change.sequence <= stressCursors[i])
                            stressOrderValid = false;
                        stressCursors[i] = change.sequence;
                    }
                    if (stressCursors[i] != context.changes.nextCursor)
                        stressOrderValid = false;
                }
                ++stressDeliveries[i];
            });
    }
    (void)stressSync.RegisterWith(stressScheduler, stressScenes);
    stressScheduler.Update(stressScene.world, 1.0f / 60.0f);
    for (std::size_t i = 0; i < stressMutations; ++i)
    {
        (void)stressScene.world.CreateEntity("stress-" + std::to_string(i));
        stressScheduler.Update(stressScene.world, 1.0f / 60.0f);
    }
    for (std::size_t i = 0; i < stressConsumers; ++i)
        if (stressDeliveries[i] != stressMutations + 1 ||
            stressCursors[i] != stressScene.world.GetChangeCursor())
            stressOrderValid = false;
    if (!stressOrderValid || stressSync.Stats().consumerFailures != 0 ||
        stressSync.Stats().deliveredBatches != stressConsumers * (stressMutations + 1))
        return 55;
    if (!stressSync.UnregisterFrom(stressScheduler)) return 56;

    // Backpressure isolation: a fast consumer continues to acknowledge each
    // frame while a failing peer crosses its pending-work budget and is reset
    // by a full synchronization at the current high-water mark.
    SceneManager pressureScenes;
    Scene& pressureScene = pressureScenes.NewScene(L"Independent Consumer Backpressure");
    SystemScheduler pressureScheduler;
    SceneRuntimeSynchronization pressureSync;
    SceneRuntimeSynchronization::RetentionPolicy pressurePolicy;
    pressurePolicy.maxBatchRecords = 2;
    pressurePolicy.maxLagFrames = 1;
    pressurePolicy.maxPendingChanges = 2;
    pressureSync.SetRetentionPolicy(pressurePolicy);
    std::size_t fastPressureDeliveries = 0;
    std::size_t slowPressureFailures = 0;
    std::size_t slowPressureRecoveries = 0;
    std::uint64_t fastPressureCursor = 0;
    (void)pressureSync.RegisterConsumer("pressure-fast",
        [&](const World&, const SceneRuntimeSyncContext& context)
        {
            ++fastPressureDeliveries;
            if (!context.fullResynchronization)
                fastPressureCursor = context.changes.nextCursor;
        });
    (void)pressureSync.RegisterConsumer("pressure-slow",
        [&](const World&, const SceneRuntimeSyncContext& context)
        {
            if (context.fullResynchronization)
            {
                if (context.recoveryReason == SceneRuntimeSyncRecoveryReason::ConsumerLagExceeded)
                    ++slowPressureRecoveries;
                return;
            }
            ++slowPressureFailures;
            throw std::runtime_error("intentional pressure backpressure");
        });
    (void)pressureSync.RegisterWith(pressureScheduler, pressureScenes);
    pressureScheduler.Update(pressureScene.world, 1.0f / 60.0f);
    for (int i = 0; i < 8; ++i)
    {
        (void)pressureScene.world.CreateEntity("pressure-" + std::to_string(i));
        pressureScheduler.Update(pressureScene.world, 1.0f / 60.0f);
    }
    const auto pressureDiagnostics = pressureSync.Diagnostics();
    if (fastPressureDeliveries != 9 || slowPressureFailures == 0 ||
        slowPressureRecoveries == 0 ||
        fastPressureCursor != pressureScene.world.GetChangeCursor() ||
        pressureDiagnostics.consumers.size() != 2 ||
        pressureDiagnostics.consumers[0].acknowledgedCursor != pressureScene.world.GetChangeCursor() ||
        pressureDiagnostics.consumers[1].pendingChangeCount > pressurePolicy.maxPendingChanges ||
        pressureDiagnostics.journalRetainedRecords > World::MaxChangeJournalRecords)
        return 57;
    if (!pressureSync.UnregisterFrom(pressureScheduler)) return 58;

    // Snapshot boundary adversary: mutate the World after constructing the
    // first payload. The coordinator must reject that payload, leave the
    // consumer uninitialized, and retry against a stable cursor next frame.
    SceneManager boundaryScenes;
    Scene& boundaryScene = boundaryScenes.NewScene(L"Snapshot Boundary Mutation");
    SystemScheduler boundaryScheduler;
    SceneRuntimeSynchronization boundarySync;
    std::size_t boundaryProviderAttempts = 0;
    std::size_t boundaryDeliveries = 0;
    bool boundaryPayloadConsistent = false;
    boundarySync.SetSnapshotProvider([&boundaryProviderAttempts](const World& world)
        -> SceneRuntimeSyncSnapshot::Payload
    {
        auto captured = std::make_shared<const std::vector<Entity>>(world.GetEntities());
        if (boundaryProviderAttempts++ == 0)
            (void)const_cast<World&>(world).CreateEntity("snapshot-boundary-race");
        return captured;
    });
    (void)boundarySync.RegisterConsumer("snapshot-boundary-consumer",
        [&boundaryDeliveries, &boundaryPayloadConsistent](
            const World& world, const SceneRuntimeSyncContext& context)
        {
            if (!context.fullResynchronization || !context.snapshot) return;
            const auto payload = context.snapshot->PayloadAs<std::vector<Entity>>();
            boundaryPayloadConsistent = payload &&
                payload->size() == world.GetEntities().size() &&
                context.snapshot->WorldId() == world.GetWorldId() &&
                context.snapshot->JournalCursor() == context.changes.nextCursor &&
                context.snapshot->JournalCursor() == world.GetChangeCursor();
            ++boundaryDeliveries;
        });
    (void)boundarySync.RegisterWith(boundaryScheduler, boundaryScenes);
    boundaryScheduler.Update(boundaryScene.world, 1.0f / 60.0f);
    const auto rejectedBoundary = boundarySync.Diagnostics();
    if (boundaryDeliveries != 0 || boundarySync.Stats().snapshotFailures != 1 ||
        rejectedBoundary.consumers.size() != 1 ||
        rejectedBoundary.consumers[0].initialized ||
        rejectedBoundary.consumers[0].lastFailureKind !=
            SceneRuntimeSynchronization::FailureKind::SnapshotFailure)
        return 59;
    boundaryScheduler.Update(boundaryScene.world, 1.0f / 60.0f);
    const auto acceptedBoundary = boundarySync.Diagnostics();
    if (boundaryDeliveries != 1 || !boundaryPayloadConsistent ||
        boundaryProviderAttempts != 2 ||
        acceptedBoundary.consumers.size() != 1 ||
        !acceptedBoundary.consumers[0].initialized ||
        acceptedBoundary.consumers[0].acknowledgedCursor != boundaryScene.world.GetChangeCursor() ||
        boundarySync.Stats().snapshotFailures != 1)
        return 60;
    if (!boundarySync.UnregisterFrom(boundaryScheduler)) return 61;


    // Cancellation from a peer thread while a callback is in flight must be
    // observed before acknowledgement. The retry is dispatched on the same
    // owner thread and succeeds after the shared token is re-armed.
    SceneManager concurrentCancelScenes;
    Scene& concurrentCancelScene = concurrentCancelScenes.NewScene(L"Concurrent Cancellation");
    SystemScheduler concurrentCancelScheduler;
    SceneRuntimeSynchronization concurrentCancelSync;
    SceneRuntimeSynchronization::CancellationSource concurrentCancellation;
    SceneRuntimeSynchronization::ConsumerOptions concurrentCancelOptions;
    concurrentCancelOptions.cancellation = concurrentCancellation.Token();
    std::mutex concurrentCancelMutex;
    std::condition_variable concurrentCancelCondition;
    bool concurrentCallbackEntered = false;
    bool releaseConcurrentCallback = false;
    bool retryConcurrentDelivery = false;
    bool firstConcurrentDispatchDone = false;
    int concurrentCancelCalls = 0;
    (void)concurrentCancelSync.RegisterConsumer("concurrent-cancellation",
        [&](const World&, const SceneRuntimeSyncContext&)
        {
            ++concurrentCancelCalls;
            if (concurrentCancelCalls == 1)
            {
                std::unique_lock<std::mutex> lock(concurrentCancelMutex);
                concurrentCallbackEntered = true;
                concurrentCancelCondition.notify_all();
                concurrentCancelCondition.wait(lock, [&] { return releaseConcurrentCallback; });
            }
        }, concurrentCancelOptions);
    (void)concurrentCancelSync.RegisterWith(concurrentCancelScheduler, concurrentCancelScenes);
    std::thread concurrentCancelDispatcher([&]
    {
        concurrentCancelScheduler.Update(concurrentCancelScene.world, 1.0f / 60.0f);
        std::unique_lock<std::mutex> lock(concurrentCancelMutex);
        firstConcurrentDispatchDone = true;
        concurrentCancelCondition.notify_all();
        concurrentCancelCondition.wait(lock, [&] { return retryConcurrentDelivery; });
        lock.unlock();
        concurrentCancelScheduler.Update(concurrentCancelScene.world, 1.0f / 60.0f);
    });
    {
        std::unique_lock<std::mutex> lock(concurrentCancelMutex);
        concurrentCancelCondition.wait(lock, [&] { return concurrentCallbackEntered; });
    }
    concurrentCancellation.Cancel();
    {
        std::lock_guard<std::mutex> lock(concurrentCancelMutex);
        releaseConcurrentCallback = true;
    }
    concurrentCancelCondition.notify_all();
    {
        std::unique_lock<std::mutex> lock(concurrentCancelMutex);
        concurrentCancelCondition.wait(lock, [&] { return firstConcurrentDispatchDone; });
    }
    const auto cancelledInFlight = concurrentCancelSync.Diagnostics();
    if (concurrentCancelSync.Stats().cancelledDeliveries != 1 ||
        cancelledInFlight.consumers.size() != 1 ||
        cancelledInFlight.consumers[0].initialized)
    {
        {
            std::lock_guard<std::mutex> lock(concurrentCancelMutex);
            retryConcurrentDelivery = true;
        }
        concurrentCancelCondition.notify_all();
        concurrentCancelDispatcher.join();
        return 62;
    }
    concurrentCancellation.Reset();
    {
        std::lock_guard<std::mutex> lock(concurrentCancelMutex);
        retryConcurrentDelivery = true;
    }
    concurrentCancelCondition.notify_all();
    concurrentCancelDispatcher.join();
    const auto retriedConcurrent = concurrentCancelSync.Diagnostics();
    if (concurrentCancelCalls != 2 ||
        concurrentCancelSync.Stats().deliveredBatches != 1 ||
        retriedConcurrent.consumers.size() != 1 ||
        !retriedConcurrent.consumers[0].initialized)
        return 63;
    if (!concurrentCancelSync.UnregisterFrom(concurrentCancelScheduler)) return 64;

    std::cout << "Scene runtime synchronization tests passed.\n";
    return 0;
}
