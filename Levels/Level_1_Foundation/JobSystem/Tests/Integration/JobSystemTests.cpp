#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Core/JobGroup.hpp"
#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"
#include "GPlatform/Core/TaskGraph.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    void Require(const bool condition)
    {
        if (!condition) std::abort();
    }
}

int main()
{
    GPlatform::Core::JobSystem jobs;
    const bool firstStart = jobs.Start(2);
    Require(firstStart);
    Require(jobs.IsRunning());
    Require(jobs.WorkerCount() == 2);

    // Real automatic worker scaling: queued pressure grows the pool and an
    // idle grace period shrinks it back to the configured minimum.
    GPlatform::Core::JobSystem scalingJobs;
    Require(scalingJobs.ConfigureWorkerScaling(1, 4, 1, std::chrono::milliseconds(80)));
    Require(scalingJobs.Start(1));
    std::promise<void> scalingGate;
    auto scalingRelease = scalingGate.get_future().share();
    std::vector<std::future<void>> scalingTasks;
    scalingTasks.reserve(24);
    for (int index = 0; index < 24; ++index)
        scalingTasks.push_back(scalingJobs.Submit([scalingRelease] { scalingRelease.wait(); }));
    const auto scaleDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (scalingJobs.WorkerCount() < 2 && std::chrono::steady_clock::now() < scaleDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    Require(scalingJobs.WorkerCount() >= 2);
    scalingGate.set_value();
    for (auto& task : scalingTasks) task.get();
    const auto shrinkDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (scalingJobs.WorkerCount() > 1 && std::chrono::steady_clock::now() < shrinkDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    Require(scalingJobs.WorkerCount() == 1);
    Require(scalingJobs.Shutdown().completed);

    // A task exception is reported, remains observable via its future, and
    // does not terminate the worker or prevent subsequent work.
    GPlatform::Core::JobSystem faultJobs;
    Require(faultJobs.Start(1));
    std::atomic<int> handledFailures{0};
    std::atomic<bool> handlerContextValid{false};
    std::atomic<bool> handlerTenantContextValid{false};
    std::atomic<bool> namedTenantFailureContextValid{false};
    faultJobs.SetFailureHandler([&](const GPlatform::Core::JobFailure& failure)
    {
        if (failure.jobId != 0 && failure.workerIndex == 0 && failure.exception)
            handlerContextValid.store(true, std::memory_order_release);
        if (failure.tenantId == 0 &&
            failure.serviceClass == GPlatform::Core::JobServiceClass::Production)
            handlerTenantContextValid.store(true, std::memory_order_release);
        if (failure.tenantId == 909 &&
            failure.serviceClass == GPlatform::Core::JobServiceClass::Background)
            namedTenantFailureContextValid.store(true, std::memory_order_release);
        handledFailures.fetch_add(1, std::memory_order_relaxed);
    });
    auto isolatedFailure = faultJobs.Submit(GPlatform::Core::JobPriority::High, []
    { throw std::runtime_error("isolated worker failure"); });
    bool originalExceptionPreserved = false;
    try { isolatedFailure.get(); }
    catch (const std::runtime_error& error)
    { originalExceptionPreserved = std::string(error.what()) == "isolated worker failure"; }
    Require(originalExceptionPreserved);
    Require(faultJobs.Submit([] { return 73; }).get() == 73);
    Require(handledFailures.load(std::memory_order_relaxed) == 1);
    Require(faultJobs.FailureCount() == 1);
    Require(handlerContextValid.load(std::memory_order_acquire));
    Require(handlerTenantContextValid.load(std::memory_order_acquire));
    auto tenantFailure = faultJobs.SubmitForTenant(
        909, GPlatform::Core::JobServiceClass::Background, []
        { throw std::runtime_error("tenant-scoped task failure"); });
    bool tenantFailurePropagated = false;
    try { tenantFailure.get(); }
    catch (const std::runtime_error&) { tenantFailurePropagated = true; }
    Require(tenantFailurePropagated);
    Require(namedTenantFailureContextValid.load(std::memory_order_acquire));

    // Even a throwing failure handler cannot terminate a worker.
    faultJobs.SetFailureHandler([](const GPlatform::Core::JobFailure&)
    { throw std::runtime_error("diagnostic handler failure"); });
    auto handlerFailure = faultJobs.Submit([] { throw std::logic_error("second task failure"); });
    bool secondTaskFailurePreserved = false;
    try { handlerFailure.get(); }
    catch (const std::logic_error&) { secondTaskFailurePreserved = true; }
    Require(secondTaskFailurePreserved);
    Require(faultJobs.Submit([] { return 91; }).get() == 91);
    Require(faultJobs.FailureCount() == 3);
    Require(faultJobs.Shutdown().completed);

    // Queue tasks behind a gate to verify real dequeue order deterministically.
    GPlatform::Core::JobSystem priorityJobs;
    Require(priorityJobs.Start(1));
    std::promise<void> releaseGate;
    auto gate = releaseGate.get_future().share();
    std::promise<void> gateStarted;
    auto started = gateStarted.get_future();
    auto blocker = priorityJobs.Submit([gate, &gateStarted] { gateStarted.set_value(); gate.wait(); });
    started.wait();
    std::vector<int> priorityOrder;
    std::mutex priorityMutex;
    auto record = [&](int value) { std::scoped_lock lock(priorityMutex); priorityOrder.push_back(value); };
    auto low = priorityJobs.Submit(GPlatform::Core::JobPriority::Low, record, 4);
    auto normal = priorityJobs.Submit(GPlatform::Core::JobPriority::Normal, record, 3);
    auto critical = priorityJobs.Submit(GPlatform::Core::JobPriority::Critical, record, 1);
    auto background = priorityJobs.Submit(GPlatform::Core::JobPriority::Background, record, 5);
    auto high = priorityJobs.Submit(GPlatform::Core::JobPriority::High, record, 2);
    releaseGate.set_value();
    blocker.get(); critical.get(); high.get(); normal.get(); low.get(); background.get();
    Require(priorityOrder == std::vector<int>({1, 2, 3, 4, 5}));
    Require(priorityJobs.Shutdown().completed);

    // A start deadline expires queued work without attempting unsafe thread termination.
    GPlatform::Core::JobSystem deadlineJobs;
    Require(deadlineJobs.Start(1));
    std::promise<void> deadlineGate;
    auto deadlineRelease = deadlineGate.get_future().share();
    std::promise<void> deadlineBlockerStarted;
    auto deadlineBlockerStartedFuture = deadlineBlockerStarted.get_future();
    auto deadlineBlocker = deadlineJobs.Submit([deadlineRelease, &deadlineBlockerStarted]
    { deadlineBlockerStarted.set_value(); deadlineRelease.wait(); });
    deadlineBlockerStartedFuture.wait();
    auto expiredStart = deadlineJobs.SubmitWithStartDeadline(
        std::chrono::steady_clock::now() + std::chrono::milliseconds(5), [] { return 99; });
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    deadlineGate.set_value();
    deadlineBlocker.get();
    bool startDeadlineExpired = false;
    try { (void)expiredStart.get(); }
    catch (const GPlatform::Core::JobDeadlineExceeded&) { startDeadlineExpired = true; }
    Require(startDeadlineExpired);
    Require(deadlineJobs.Shutdown().completed);

    // Among equal effective priority and service class, the earliest start
    // deadline is dispatched first, independent of enqueue order.
    GPlatform::Core::JobSystem deadlineOrderJobs;
    Require(deadlineOrderJobs.Start(1));
    std::promise<void> deadlineOrderGate;
    auto deadlineOrderRelease = deadlineOrderGate.get_future().share();
    std::promise<void> deadlineOrderStarted;
    auto deadlineOrderStartedFuture = deadlineOrderStarted.get_future();
    auto deadlineOrderBlocker = deadlineOrderJobs.Submit(
        [deadlineOrderRelease, &deadlineOrderStarted]
        { deadlineOrderStarted.set_value(); deadlineOrderRelease.wait(); });
    deadlineOrderStartedFuture.wait();
    std::vector<int> deadlineOrder;
    const auto deadlineBase = std::chrono::steady_clock::now();
    auto laterDeadlineTask = deadlineOrderJobs.SubmitWithStartDeadline(
        deadlineBase + std::chrono::seconds(5), [&deadlineOrder] { deadlineOrder.push_back(1); });
    auto earlierDeadlineTask = deadlineOrderJobs.SubmitWithStartDeadline(
        deadlineBase + std::chrono::seconds(2), [&deadlineOrder] { deadlineOrder.push_back(2); });
    deadlineOrderGate.set_value();
    deadlineOrderBlocker.get();
    laterDeadlineTask.get();
    earlierDeadlineTask.get();
    Require(deadlineOrder == std::vector<int>({2, 1}));
    Require(deadlineOrderJobs.Shutdown().completed);

    // A continuous stream of critical work must not starve a queued background job.
    GPlatform::Core::JobSystem fairnessJobs;
    Require(fairnessJobs.ConfigurePriorityAging(std::chrono::milliseconds(1)));
    Require(fairnessJobs.Start(1));
    std::promise<void> fairnessGate;
    auto fairnessRelease = fairnessGate.get_future().share();
    std::promise<void> fairnessStarted;
    auto fairnessStartedFuture = fairnessStarted.get_future();
    auto fairnessBlocker = fairnessJobs.Submit([fairnessRelease, &fairnessStarted]
    { fairnessStarted.set_value(); fairnessRelease.wait(); });
    fairnessStartedFuture.wait();
    std::atomic<bool> backgroundExecuted{false};
    auto backgroundJob = fairnessJobs.SubmitForTenant(
        505, GPlatform::Core::JobServiceClass::Production,
        GPlatform::Core::JobPriority::Background, [&]
        { backgroundExecuted.store(true, std::memory_order_release); });
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    std::vector<std::future<void>> criticalBurst;
    criticalBurst.reserve(32);
    for (int index = 0; index < 32; ++index)
        criticalBurst.push_back(fairnessJobs.SubmitForTenant(
            505, GPlatform::Core::JobServiceClass::Production,
            GPlatform::Core::JobPriority::Critical, [] {}));
    fairnessGate.set_value();
    fairnessBlocker.get();
    backgroundJob.get();
    Require(backgroundExecuted.load(std::memory_order_acquire));
    for (auto& job : criticalBurst) job.get();
    Require(fairnessJobs.Shutdown().completed);

    // Tenant arbitration shares service fairly between equal-effective-priority
    // tenants instead of draining one tenant's complete submission burst.
    GPlatform::Core::JobSystem tenantJobs;
    Require(tenantJobs.Start(1));
    std::promise<void> tenantGate;
    auto tenantRelease = tenantGate.get_future().share();
    std::promise<void> tenantBlockerStarted;
    auto tenantBlockerStartedFuture = tenantBlockerStarted.get_future();
    auto tenantBlocker = tenantJobs.Submit([tenantRelease, &tenantBlockerStarted]
    { tenantBlockerStarted.set_value(); tenantRelease.wait(); });
    tenantBlockerStartedFuture.wait();
    std::vector<std::uint64_t> tenantOrder;
    std::vector<std::future<void>> tenantOneJobs;
    for (int index = 0; index < 8; ++index)
        tenantOneJobs.push_back(tenantJobs.SubmitForTenant(101, [&tenantOrder]
        { tenantOrder.push_back(101); }));
    auto tenantTwoJob = tenantJobs.SubmitForTenant(202, [&tenantOrder]
    { tenantOrder.push_back(202); });
    tenantGate.set_value();
    tenantBlocker.get();
    for (auto& task : tenantOneJobs) task.get();
    tenantTwoJob.get();
    Require(tenantOrder.size() == 9);
    Require(tenantOrder[0] == 101 && tenantOrder[1] == 202);
    Require(tenantJobs.Shutdown().completed);

    // Service classes have their own aging dimension: a queued Maintenance
    // task can rise to Interactive service after waiting long enough.
    GPlatform::Core::JobSystem serviceClassJobs;
    Require(serviceClassJobs.ConfigurePriorityAging(std::chrono::milliseconds(1)));
    Require(serviceClassJobs.Start(1));
    std::promise<void> serviceGate;
    auto serviceRelease = serviceGate.get_future().share();
    std::promise<void> serviceBlockerStarted;
    auto serviceBlockerStartedFuture = serviceBlockerStarted.get_future();
    auto serviceBlocker = serviceClassJobs.Submit([serviceRelease, &serviceBlockerStarted]
    { serviceBlockerStarted.set_value(); serviceRelease.wait(); });
    serviceBlockerStartedFuture.wait();
    std::vector<int> serviceOrder;
    auto maintenanceTask = serviceClassJobs.SubmitForTenant(
        404, GPlatform::Core::JobServiceClass::Maintenance,
        GPlatform::Core::JobPriority::Critical, [&serviceOrder]
        { serviceOrder.push_back(1); });
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    auto interactiveTask = serviceClassJobs.SubmitForTenant(
        404, GPlatform::Core::JobServiceClass::Interactive,
        GPlatform::Core::JobPriority::Critical, [&serviceOrder]
        { serviceOrder.push_back(2); });
    serviceGate.set_value();
    serviceBlocker.get();
    maintenanceTask.get();
    interactiveTask.get();
    Require(serviceOrder == std::vector<int>({1, 2}));
    Require(serviceClassJobs.Shutdown().completed);

    // Tenant queue quotas reject excess queued work without affecting other tenants.
    GPlatform::Core::JobSystem tenantQuotaJobs;
    Require(tenantQuotaJobs.ConfigureTenantQueueQuota(2));
    Require(tenantQuotaJobs.Start(1));
    std::promise<void> quotaGate;
    auto quotaRelease = quotaGate.get_future().share();
    std::promise<void> quotaBlockerStarted;
    auto quotaBlockerStartedFuture = quotaBlockerStarted.get_future();
    auto quotaBlocker = tenantQuotaJobs.Submit([quotaRelease, &quotaBlockerStarted]
    { quotaBlockerStarted.set_value(); quotaRelease.wait(); });
    quotaBlockerStartedFuture.wait();
    auto quotaTaskA = tenantQuotaJobs.SubmitForTenant(303, [] {});
    auto quotaTaskB = tenantQuotaJobs.SubmitForTenant(303, [] {});
    const auto tenantSnapshots = tenantQuotaJobs.TenantSnapshots();
    bool tenantQuotaSnapshotFound = false;
    for (const auto& snapshot : tenantSnapshots)
        if (snapshot.tenantId == 303 && snapshot.pendingJobs == 2)
            tenantQuotaSnapshotFound = true;
    Require(tenantQuotaSnapshotFound);
    bool tenantQuotaRejected = false;
    try { (void)tenantQuotaJobs.SubmitForTenant(303, [] {}); }
    catch (const std::runtime_error&) { tenantQuotaRejected = true; }
    Require(tenantQuotaRejected);
    quotaGate.set_value();
    quotaBlocker.get();
    quotaTaskA.get();
    quotaTaskB.get();
    Require(tenantQuotaJobs.Shutdown().completed);

    // Job groups own an independent submission scope, batch, counters and close state.
    GPlatform::Core::JobGroup group(jobs);
    std::atomic<int> groupedCompleted{0};
    std::vector<std::function<void(std::stop_token)>> batchTasks;
    for (int index = 0; index < 8; ++index)
        batchTasks.emplace_back([&groupedCompleted](std::stop_token token)
        {
            if (!token.stop_requested())
                groupedCompleted.fetch_add(1, std::memory_order_relaxed);
        });
    auto batch = group.SubmitBatch(std::move(batchTasks), GPlatform::Core::JobPriority::High);
    Require(batch.FullySubmitted());
    Require(batch.jobs.size() == 8);
    for (auto& job : batch.jobs) job.get();
    auto groupedValue = group.Submit([] { return 42; });
    Require(groupedValue.get() == 42);
    group.CloseAndWait();
    const auto groupSnapshot = group.Snapshot();
    Require(groupSnapshot.submitted == 9);
    Require(groupSnapshot.succeeded == 9);
    Require(groupSnapshot.outstanding == 0);
    Require(groupSnapshot.completed && !groupSnapshot.accepting);
    Require(groupedCompleted.load(std::memory_order_relaxed) == 8);
    bool closedGroupRejected = false;
    try { (void)group.Submit([] {}); }
    catch (const std::logic_error&) { closedGroupRejected = true; }
    Require(closedGroupRejected);

    // A worker-side shutdown request must not block on the lifecycle mutex
    // held by an external shutdown caller waiting for that worker to exit.
    GPlatform::Core::JobSystem concurrentShutdownJobs;
    Require(concurrentShutdownJobs.Start(1));
    std::promise<void> concurrentShutdownGate;
    auto concurrentShutdownRelease = concurrentShutdownGate.get_future().share();
    std::promise<void> concurrentShutdownStarted;
    auto concurrentShutdownStartedFuture = concurrentShutdownStarted.get_future();
    auto workerShutdownRequest = concurrentShutdownJobs.Submit(
        [&concurrentShutdownJobs, concurrentShutdownRelease, &concurrentShutdownStarted]
        {
            concurrentShutdownStarted.set_value();
            concurrentShutdownRelease.wait();
            (void)concurrentShutdownJobs.Shutdown();
        });
    concurrentShutdownStartedFuture.wait();
    auto externalShutdown = std::async(std::launch::async, [&concurrentShutdownJobs]
    { return concurrentShutdownJobs.Shutdown(); });
    const auto concurrentShutdownDeadline = std::chrono::steady_clock::now() +
        std::chrono::seconds(2);
    while (concurrentShutdownJobs.IsRunning() &&
        std::chrono::steady_clock::now() < concurrentShutdownDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Require(!concurrentShutdownJobs.IsRunning());
    concurrentShutdownGate.set_value();
    workerShutdownRequest.get();
    Require(externalShutdown.get().completed);

    // A worker must not block waiting for work that may require the same pool.
    // The guard turns a one-worker nested wait into a deterministic error.
    GPlatform::Core::JobSystem nestedGroupJobs;
    Require(nestedGroupJobs.Start(1));
    GPlatform::Core::JobGroup nestedGroup(nestedGroupJobs);
    auto nestedWait = nestedGroup.Submit([&nestedGroup]
    {
        bool rejectedWait = false;
        try { nestedGroup.Wait(); }
        catch (const std::logic_error&) { rejectedWait = true; }
        return rejectedWait;
    });
    Require(nestedWait.get());
    nestedGroup.CloseAndWait();
    Require(nestedGroupJobs.Shutdown().completed);

    // Failures remain observable through the future and the group-level counters.
    GPlatform::Core::JobGroup failingGroup(jobs);
    auto failedGroupedJob = failingGroup.Submit([] { throw std::runtime_error("group task failure"); });
    bool groupedFailurePropagated = false;
    try { failedGroupedJob.get(); }
    catch (const std::runtime_error&) { groupedFailurePropagated = true; }
    failingGroup.CloseAndWait();
    Require(groupedFailurePropagated);
    Require(failingGroup.Snapshot().failed == 1);

    // A task that throws after cancellation was requested is a failure,
    // not a cooperatively cancelled completion.
    GPlatform::Core::JobGroup cancelledFailureGroup(jobs);
    std::promise<void> cancelledFailureStarted;
    auto cancelledFailureStartedFuture = cancelledFailureStarted.get_future();
    auto cancelledFailure = cancelledFailureGroup.Submit(
        [&cancelledFailureStarted](std::stop_token)
        {
            cancelledFailureStarted.set_value();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            throw std::runtime_error("failure after cancellation request");
        });
    cancelledFailureStartedFuture.wait();
    Require(cancelledFailureGroup.Cancel());
    bool cancelledFailurePropagated = false;
    try { cancelledFailure.get(); }
    catch (const std::runtime_error&) { cancelledFailurePropagated = true; }
    cancelledFailureGroup.Wait();
    const auto cancelledFailureSnapshot = cancelledFailureGroup.Snapshot();
    Require(cancelledFailurePropagated);
    Require(cancelledFailureSnapshot.failed == 1);
    Require(cancelledFailureSnapshot.cancelled == 0);

    // Cancellation is delivered as a real stop token to running group tasks.
    GPlatform::Core::JobGroup cancellableGroup(jobs);
    std::promise<void> groupTaskStarted;
    auto groupStarted = groupTaskStarted.get_future();
    auto cooperativeJob = cancellableGroup.Submit(
        [&groupTaskStarted](std::stop_token token)
        {
            groupTaskStarted.set_value();
            while (!token.stop_requested())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        });
    groupStarted.wait();
    Require(cancellableGroup.Cancel());
    cooperativeJob.get();
    cancellableGroup.Wait();
    const auto cancelledSnapshot = cancellableGroup.Snapshot();
    Require(cancelledSnapshot.stopRequested);
    Require(cancelledSnapshot.outstanding == 0);
    Require(cancelledSnapshot.cancelled == 1);

    // Affinity is enforced by the dequeue path: pinned jobs cannot be stolen by other workers.
    std::atomic<int> affinityExecutions{0};
    std::atomic<bool> wrongAffinityWorker{false};
    std::vector<std::future<void>> affinityJobs;
    affinityJobs.reserve(64);
    for (int index = 0; index < 64; ++index)
    {
        affinityJobs.push_back(jobs.Submit(GPlatform::Core::JobAffinity::Worker(1),
            [&jobs, &affinityExecutions, &wrongAffinityWorker]
            {
                if (jobs.CurrentWorkerIndex() != 1)
                    wrongAffinityWorker.store(true, std::memory_order_relaxed);
                affinityExecutions.fetch_add(1, std::memory_order_relaxed);
            }));
    }
    for (auto& job : affinityJobs) job.get();
    Require(affinityExecutions.load(std::memory_order_relaxed) == 64);
    Require(!wrongAffinityWorker.load(std::memory_order_relaxed));
    Require(jobs.CurrentWorkerIndex() == GPlatform::Core::JobSystem::ExternalThreadIndex);

    bool invalidAffinityRejected = false;
    try
    {
        (void)jobs.Submit(GPlatform::Core::JobAffinity::Worker(31), [] {});
    }
    catch (const std::invalid_argument&) { invalidAffinityRejected = true; }
    Require(invalidAffinityRejected);
    bool emptyAffinityRejected = false;
    try
    {
        (void)jobs.Submit(GPlatform::Core::JobAffinity::Workers(0), [] {});
    }
    catch (const std::invalid_argument&) { emptyAffinityRejected = true; }
    Require(emptyAffinityRejected);

    auto sum = jobs.Submit([](int left, int right) { return left + right; }, 19, 23);
    Require(sum.get() == 42);

    // Force a queue imbalance: even submissions are routed to worker 0 and
    // deliberately take longer, while worker 1 drains its own short jobs and
    // must steal older work from worker 0's deque.
    std::vector<std::future<void>> imbalancedJobs;
    imbalancedJobs.reserve(400);
    for (int index = 0; index < 400; ++index)
    {
        imbalancedJobs.push_back(jobs.Submit([index]
        {
            if ((index % 2) == 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }));
    }
    for (auto& job : imbalancedJobs) job.get();
    Require(jobs.StealCount() > 0);
    Require(jobs.PendingCount() == 0);

    // Read/read access to the same runtime resource is safe to execute in parallel.
    GPlatform::Core::RuntimeTaskCoordinator coordinator;
    std::atomic<int> readTasksCompleted{0};
    Require(coordinator.RegisterTask("read-a", {}, {{"scene-snapshot", GPlatform::Core::RuntimeResourceAccessMode::Read}},
        [&] { readTasksCompleted.fetch_add(1, std::memory_order_relaxed); }));
    Require(coordinator.RegisterTask("read-b", {}, {{"scene-snapshot", GPlatform::Core::RuntimeResourceAccessMode::Read}},
        [&] { readTasksCompleted.fetch_add(1, std::memory_order_relaxed); }));
    Require(coordinator.RegisterTask("consume", {"read-a", "read-b"},
        {{"render-packet", GPlatform::Core::RuntimeResourceAccessMode::Write}},
        [&] { Require(readTasksCompleted.load(std::memory_order_relaxed) == 2); }));

    const auto coordinated = coordinator.Execute(jobs);
    Require(coordinated.completedTasks == 3);
    Require(coordinated.executionBatches == 2);
    Require(coordinated.maximumBatchSize == 2);
    Require(readTasksCompleted.load(std::memory_order_relaxed) == 2);
    Require(!coordinator.IsExecuting());

    // A write hazard on a shared resource forces a barrier between the tasks.
    GPlatform::Core::RuntimeTaskCoordinator writerCoordinator;
    std::atomic<int> activeWriters{0};
    std::atomic<int> maximumActiveWriters{0};
    const auto writer = [&]
    {
        const int active = activeWriters.fetch_add(1, std::memory_order_acq_rel) + 1;
        int observed = maximumActiveWriters.load(std::memory_order_relaxed);
        while (observed < active && !maximumActiveWriters.compare_exchange_weak(
            observed, active, std::memory_order_relaxed)) {}
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        activeWriters.fetch_sub(1, std::memory_order_acq_rel);
    };
    Require(writerCoordinator.RegisterTask("writer-a", {},
        {{"world-transform", GPlatform::Core::RuntimeResourceAccessMode::Write}}, writer));
    Require(writerCoordinator.RegisterTask("writer-b", {},
        {{"world-transform", GPlatform::Core::RuntimeResourceAccessMode::Write}}, writer));
    const auto writers = writerCoordinator.Execute(jobs);
    Require(writers.completedTasks == 2);
    Require(writers.executionBatches == 2);
    Require(maximumActiveWriters.load(std::memory_order_relaxed) == 1);

    // Coordinator execution is an external-thread operation because it waits
    // for submitted futures. Reject worker callers before changing coordinator state.
    GPlatform::Core::RuntimeTaskCoordinator workerCoordinator;
    Require(workerCoordinator.RegisterTask("worker-coordinator-task", {}, {}, [] {}));
    auto workerCoordinatorCall = jobs.Submit([&]
    {
        bool rejectedWorkerCall = false;
        try { (void)workerCoordinator.Execute(jobs); }
        catch (const std::logic_error&) { rejectedWorkerCall = true; }
        return rejectedWorkerCall;
    });
    Require(workerCoordinatorCall.get());
    Require(!workerCoordinator.IsExecuting());

    // A failed batch is fully joined and prevents dependent batches from running.
    GPlatform::Core::RuntimeTaskCoordinator failing;
    std::atomic<bool> dependentRan{false};
    Require(failing.RegisterTask("failure", {}, {}, []
    {
        throw std::runtime_error("runtime task failure");
    }));
    Require(failing.RegisterTask("must-not-run", {"failure"}, {},
        [&] { dependentRan.store(true, std::memory_order_relaxed); }));
    bool taskFailurePropagated = false;
    try { (void)failing.Execute(jobs); }
    catch (const std::runtime_error&) { taskFailurePropagated = true; }
    Require(taskFailurePropagated && !dependentRan.load(std::memory_order_relaxed));
    Require(!failing.IsExecuting());

    // Cyclic task dependencies are rejected instead of deadlocking worker threads.
    GPlatform::Core::RuntimeTaskCoordinator cyclic;
    Require(cyclic.RegisterTask("cycle-a", {"cycle-b"}, {}, [] {}));
    Require(cyclic.RegisterTask("cycle-b", {"cycle-a"}, {}, [] {}));
    bool cycleRejected = false;
    try { (void)cyclic.Execute(jobs); }
    catch (const std::logic_error&) { cycleRejected = true; }
    Require(cycleRejected);

    std::atomic<int> completed{0};
    for (int index = 0; index < 128; ++index)
        (void)jobs.Submit([&completed] { completed.fetch_add(1, std::memory_order_relaxed); });

    jobs.Shutdown();
    Require(completed.load(std::memory_order_relaxed) == 128);
    Require(!jobs.IsRunning());

    bool rejected = false;
    try { (void)jobs.Submit([] {}); }
    catch (const std::logic_error&) { rejected = true; }
    Require(rejected);

    const bool restarted = jobs.Start(1);
    Require(restarted);
    auto failure = jobs.Submit([]() -> int { throw std::runtime_error("expected"); });
    bool propagated = false;
    try { (void)failure.get(); }
    catch (const std::runtime_error&) { propagated = true; }
    Require(propagated);
    jobs.Shutdown();

    GPlatform::Core::JobSystem slowJobs;
    Require(slowJobs.Start(1));
    auto slowJob = slowJobs.Submit([] { std::this_thread::sleep_for(std::chrono::milliseconds(40)); });
    const auto shutdownReport = slowJobs.Shutdown(std::chrono::milliseconds(1));
    Require(shutdownReport.completed);
    Require(shutdownReport.exceededTimeout);
    Require(shutdownReport.activeWorkersAtTimeout == 1);
    slowJob.get();
    Require(slowJobs.WorkerCount() == 0);
    Require(slowJobs.Shutdown().completed);
    // Bounded queue admission blocks external producers at capacity and
    // resumes them as workers dequeue; hysteresis clears pressure on recovery.
    GPlatform::Core::JobSystem backpressureJobs;
    Require(backpressureJobs.ConfigureQueueBackpressure(1, 100, 50));
    Require(backpressureJobs.Start(1));
    std::promise<void> backpressureGate;
    auto backpressureRelease = backpressureGate.get_future().share();
    std::promise<void> backpressureStarted;
    auto backpressureStartedFuture = backpressureStarted.get_future();
    auto runningBackpressureJob = backpressureJobs.Submit(
        [backpressureRelease, &backpressureStarted]
        {
            backpressureStarted.set_value();
            backpressureRelease.wait();
        });
    backpressureStartedFuture.wait();
    auto queuedBackpressureJob = backpressureJobs.Submit([] { return 10; });
    auto blockedProducer = std::async(std::launch::async, [&backpressureJobs]
    {
        return backpressureJobs.Submit([] { return 20; });
    });
    const auto blockedDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (backpressureJobs.BackpressureSnapshot().blockedProducers == 0 &&
        std::chrono::steady_clock::now() < blockedDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const auto saturatedSnapshot = backpressureJobs.BackpressureSnapshot();
    Require(saturatedSnapshot.capacity == 1);
    Require(saturatedSnapshot.pendingJobs == 1);
    Require(saturatedSnapshot.blockedProducers == 1);
    Require(saturatedSnapshot.backpressured);
    backpressureGate.set_value();
    runningBackpressureJob.get();
    Require(queuedBackpressureJob.get() == 10);
    auto admittedAfterDrain = blockedProducer.get();
    Require(admittedAfterDrain.get() == 20);
    const auto recoveredSnapshot = backpressureJobs.BackpressureSnapshot();
    Require(recoveredSnapshot.pendingJobs == 0);
    Require(recoveredSnapshot.blockedProducers == 0);
    Require(!recoveredSnapshot.backpressured);
    Require(backpressureJobs.Shutdown().completed);

    // A worker must not block while recursively submitting into its own full
    // bounded queue. TrySubmit provides a non-blocking admission path.
    GPlatform::Core::JobSystem nestedBackpressureJobs;
    Require(nestedBackpressureJobs.ConfigureQueueBackpressure(1, 100, 50));
    Require(nestedBackpressureJobs.Start(1));
    std::promise<void> nestedStarted;
    auto nestedStartedFuture = nestedStarted.get_future();
    std::promise<void> releaseNested;
    auto releaseNestedFuture = releaseNested.get_future().share();
    std::atomic<bool> workerSubmissionRejected{false};
    auto nestedProducer = nestedBackpressureJobs.Submit([&]
    {
        nestedStarted.set_value();
        releaseNestedFuture.wait();
        try { (void)nestedBackpressureJobs.Submit([] {}); }
        catch (const std::runtime_error&) { workerSubmissionRejected.store(true, std::memory_order_release); }
    });
    nestedStartedFuture.wait();
    auto capacityFiller = nestedBackpressureJobs.Submit([] { return 17; });
    auto rejectedWithoutBlocking = nestedBackpressureJobs.TrySubmit([] { return 23; });
    Require(!rejectedWithoutBlocking.has_value());
    Require(nestedBackpressureJobs.BackpressureSnapshot().rejectedSubmissions == 1);
    releaseNested.set_value();
    nestedProducer.get();
    Require(workerSubmissionRejected.load(std::memory_order_acquire));
    Require(capacityFiller.get() == 17);
    auto acceptedWithoutBlocking = nestedBackpressureJobs.TrySubmit(
        GPlatform::Core::JobAffinity::Any(), GPlatform::Core::JobPriority::Low, [] { return 29; });
    Require(acceptedWithoutBlocking.has_value());
    Require(acceptedWithoutBlocking->get() == 29);
    Require(nestedBackpressureJobs.Shutdown().completed);

    // Typed TaskGraph results, dependency ordering, and weighted critical path.
    GPlatform::Core::TaskGraph typedGraph;
    std::atomic<int> typedGraphOrder{0};
    auto graphRoot = typedGraph.AddTask("root", [&]
    {
        typedGraphOrder.store(1, std::memory_order_release);
        return 21;
    }, std::chrono::milliseconds(4));
    auto graphLeft = typedGraph.AddTask("left", [&]
    {
        Require(typedGraphOrder.load(std::memory_order_acquire) == 1);
        return 21;
    }, std::chrono::milliseconds(7));
    auto graphJoin = typedGraph.AddTask("join", [&, graphRoot, graphLeft]
    {
        Require(graphRoot.Get() + graphLeft.Get() == 42);
        typedGraphOrder.store(2, std::memory_order_release);
    }, std::chrono::milliseconds(3));
    typedGraph.AddDependency(graphRoot, graphLeft);
    typedGraph.AddDependency(graphRoot, graphJoin);
    typedGraph.AddDependency(graphLeft, graphJoin);
    const auto criticalPath = typedGraph.CriticalPath();
    Require(criticalPath.taskNames == std::vector<std::string>({"root", "left", "join"}));
    Require(criticalPath.estimatedDuration == std::chrono::milliseconds(14));
    const auto graphReport = typedGraph.Execute(jobs);
    Require(graphReport.completedTasks == 3);
    Require(graphReport.executionBatches == 3);
    Require(graphReport.criticalPathEstimate == std::chrono::milliseconds(14));
    Require(graphRoot.Get() == 21 && graphLeft.Get() == 21);
    Require(typedGraphOrder.load(std::memory_order_acquire) == 2);

    // Equal and zero duration estimates must still preserve the complete critical path.
    GPlatform::Core::TaskGraph zeroEstimateGraph;
    auto zeroRoot = zeroEstimateGraph.AddTask("zero-root", [] {});
    auto zeroMiddle = zeroEstimateGraph.AddTask("zero-middle", [] {});
    auto zeroLeaf = zeroEstimateGraph.AddTask("zero-leaf", [] {});
    zeroEstimateGraph.AddDependency(zeroRoot, zeroMiddle);
    zeroEstimateGraph.AddDependency(zeroMiddle, zeroLeaf);
    const auto zeroCriticalPath = zeroEstimateGraph.CriticalPath();
    Require(zeroCriticalPath.taskNames ==
        std::vector<std::string>({"zero-root", "zero-middle", "zero-leaf"}));
    Require(zeroCriticalPath.estimatedDuration == std::chrono::nanoseconds::zero());
    Require(zeroEstimateGraph.RemoveDependency(zeroMiddle, zeroLeaf));
    Require(!zeroEstimateGraph.RemoveDependency(zeroMiddle, zeroLeaf));

    // TaskGraph rejects worker-thread execution without consuming the graph.
    GPlatform::Core::TaskGraph workerTypedGraph;
    auto workerTypedResult = workerTypedGraph.AddTask("worker-guard", [] { return 7; });
    auto workerGraphCall = jobs.Submit([&]
    {
        try { (void)workerTypedGraph.Execute(jobs); }
        catch (const std::logic_error&) { return true; }
        return false;
    });
    Require(workerGraphCall.get());
    Require(workerTypedGraph.Execute(jobs).completedTasks == 1);
    Require(workerTypedResult.Get() == 7);

    // If a later submission in a ready batch is rejected during shutdown,
    // TaskGraph still waits for every node already accepted by the pool.
    GPlatform::Core::JobSystem partialGraphJobs;
    Require(partialGraphJobs.ConfigureQueueBackpressure(1, 100, 50));
    Require(partialGraphJobs.Start(1));
    std::promise<void> partialGraphGate;
    auto partialGraphRelease = partialGraphGate.get_future().share();
    std::promise<void> partialGraphBlockerStarted;
    auto partialGraphBlockerStartedFuture = partialGraphBlockerStarted.get_future();
    auto partialGraphBlocker = partialGraphJobs.Submit(
        [partialGraphRelease, &partialGraphBlockerStarted]
        { partialGraphBlockerStarted.set_value(); partialGraphRelease.wait(); });
    partialGraphBlockerStartedFuture.wait();
    GPlatform::Core::TaskGraph partialGraph;
    std::atomic<int> partialGraphExecutions{0};
    (void)partialGraph.AddTask("accepted-before-rejection", [&]
    { partialGraphExecutions.fetch_add(1, std::memory_order_relaxed); });
    (void)partialGraph.AddTask("rejected-during-shutdown", [&]
    { partialGraphExecutions.fetch_add(100, std::memory_order_relaxed); });
    auto partialGraphExecution = std::async(std::launch::async, [&]
    {
        try { (void)partialGraph.Execute(partialGraphJobs); }
        catch (const std::logic_error&) { return true; }
        return false;
    });
    const auto partialSubmitDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (partialGraphJobs.BackpressureSnapshot().blockedProducers == 0 &&
        std::chrono::steady_clock::now() < partialSubmitDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Require(partialGraphJobs.BackpressureSnapshot().blockedProducers == 1);
    auto partialGraphShutdown = std::async(std::launch::async, [&partialGraphJobs]
    { return partialGraphJobs.Shutdown(); });
    const auto partialShutdownDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (partialGraphJobs.IsRunning() &&
        std::chrono::steady_clock::now() < partialShutdownDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Require(!partialGraphJobs.IsRunning());
    partialGraphGate.set_value();
    partialGraphBlocker.get();
    Require(partialGraphExecution.get());
    Require(partialGraphExecutions.load(std::memory_order_relaxed) == 1);
    Require(partialGraphShutdown.get().completed);
    bool partialGraphConsumed = false;
    try { (void)partialGraph.AddTask("after-partial-submit", [] {}); }
    catch (const std::logic_error&) { partialGraphConsumed = true; }
    Require(partialGraphConsumed);

    // Critical-path duration accumulation saturates instead of overflowing.
    GPlatform::Core::TaskGraph saturatedEstimateGraph;
    auto saturatedRoot = saturatedEstimateGraph.AddTask(
        "saturated-root", [] {}, std::chrono::nanoseconds::max());
    auto saturatedLeaf = saturatedEstimateGraph.AddTask(
        "saturated-leaf", [] {}, std::chrono::nanoseconds(1));
    saturatedEstimateGraph.AddDependency(saturatedRoot, saturatedLeaf);
    const auto saturatedPath = saturatedEstimateGraph.CriticalPath();
    Require(saturatedPath.estimatedDuration == std::chrono::nanoseconds::max());
    Require(saturatedPath.taskNames ==
        std::vector<std::string>({"saturated-root", "saturated-leaf"}));

    GPlatform::Core::TaskGraph cyclicTypedGraph;
    auto cycleA = cyclicTypedGraph.AddTask("cycle-a", [] {});
    auto cycleB = cyclicTypedGraph.AddTask("cycle-b", [] {});
    cyclicTypedGraph.AddDependency(cycleA, cycleB);
    cyclicTypedGraph.AddDependency(cycleB, cycleA);
    bool typedCycleRejected = false;
    try { (void)cyclicTypedGraph.CriticalPath(); }
    catch (const std::logic_error&) { typedCycleRejected = true; }
    Require(typedCycleRejected);
    Require(cyclicTypedGraph.RemoveDependency(cycleB, cycleA));
    const auto repairedCycleReport = cyclicTypedGraph.Execute(jobs);
    Require(repairedCycleReport.completedTasks == 2);

    GPlatform::Core::TaskGraph failingTypedGraph;
    auto failedNode = failingTypedGraph.AddTask("failure", [] { throw std::runtime_error("typed graph failure"); });
    bool typedFailurePropagated = false;
    try { (void)failingTypedGraph.Execute(jobs); }
    catch (const std::runtime_error& error)
    { typedFailurePropagated = std::string(error.what()) == "typed graph failure"; }
    Require(typedFailurePropagated);
    bool executedGraphMutationRejected = false;
    try { (void)failingTypedGraph.AddTask("late", [] {}); }
    catch (const std::logic_error&) { executedGraphMutationRejected = true; }
    Require(executedGraphMutationRejected);
    (void)failedNode;

    return 0;
}
