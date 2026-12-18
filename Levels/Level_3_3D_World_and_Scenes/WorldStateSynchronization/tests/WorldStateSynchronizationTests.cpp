#include "GPlatform/Scene/WorldStateSynchronization.hpp"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    using namespace GPlatform::Scene;
    struct PublishedWorldState { std::size_t entities = 0; };

    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }

    void TestCrossThreadSubmissionAndSnapshotPublication()
    {
        World world;
        WorldStateSynchronization<PublishedWorldState> sync(
            [](const World& source, PublishedWorldState& snapshot, std::string&)
            {
                snapshot.entities = source.EntityCount();
                return true;
            });

        constexpr int producerCount = 4;
        constexpr int transactionsPerProducer = 25;
        std::vector<std::thread> producers;
        for (int producer = 0; producer < producerCount; ++producer)
        {
            producers.emplace_back([&sync, producer]
            {
                for (int i = 0; i < transactionsPerProducer; ++i)
                {
                    (void)sync.Submit([producer, i](World& target, std::string&)
                    {
                        (void)target.CreateEntity("worker-" + std::to_string(producer) +
                            "-" + std::to_string(i));
                        return true;
                    });
                }
            });
        }
        for (auto& producer : producers) producer.join();

        Require(sync.Stats().pending == producerCount * transactionsPerProducer,
            "Concurrent producers lost submitted transactions.");
        Require(sync.Drain(world, 1000) == producerCount * transactionsPerProducer,
            "Owner thread did not drain every queued transaction.");
        Require(world.EntityCount() == producerCount * transactionsPerProducer,
            "Queued ECS mutations were not applied on the owner thread.");
        Require(sync.Version() == producerCount * transactionsPerProducer,
            "World version did not advance once per committed transaction.");

        const auto snapshot = sync.ReadSnapshot();
        Require(snapshot && snapshot->entities == world.EntityCount(),
            "Immutable snapshot does not reflect the committed ECS world.");
        const auto stats = sync.Stats();
        Require(stats.applied == producerCount * transactionsPerProducer &&
            stats.pending == 0, "Synchronization diagnostics are incorrect.");
    }

    void TestOptimisticConflictAndRejectedMutation()
    {
        World world;
        WorldStateSynchronization<PublishedWorldState> sync(
            [](const World& source, PublishedWorldState& snapshot, std::string&)
            {
                snapshot.entities = source.EntityCount();
                return true;
            });

        (void)sync.Submit([](World& target, std::string&)
        {
            (void)target.CreateEntity("first");
            return true;
        }, 0);
        Require(sync.Drain(world) == 1, "Initial transaction was not processed.");
        Require(sync.Version() == 1, "Initial transaction did not commit.");

        (void)sync.Submit([](World& target, std::string&)
        {
            (void)target.CreateEntity("stale");
            return true;
        }, 0);
        (void)sync.Submit([](World&, std::string& error)
        {
            error = "validation rejected transaction";
            return false;
        }, 1);
        Require(sync.Drain(world) == 2, "Conflict/rejection queue was not drained.");
        Require(world.EntityCount() == 1, "Conflicting or rejected transaction mutated the world.");
        Require(sync.Version() == 1, "Rejected transactions advanced the world version.");

        const auto conflict = sync.TakeResult();
        const auto rejected = sync.TakeResult();
        Require(conflict && conflict->status == WorldSyncStatus::Conflict,
            "Stale expected-version transaction was not reported as a conflict.");
        Require(rejected && rejected->status == WorldSyncStatus::Rejected,
            "Rejected transaction did not expose its failure result.");
        Require(sync.Stats().conflicts == 1 && sync.Stats().rejected == 1,
            "Conflict/rejection counters are incorrect.");
    }

    void TestAcceptedCommandsAreNotLostAndCompleteInSequence()
    {
        World world;
        WorldStateSynchronization<PublishedWorldState> sync(
            [](const World& source, PublishedWorldState& snapshot, std::string&)
            {
                snapshot.entities = source.EntityCount();
                return true;
            });

        constexpr std::uint64_t commandCount = 11;
        std::vector<std::uint64_t> submittedIds;
        for (std::uint64_t i = 0; i < commandCount; ++i)
        {
            submittedIds.push_back(sync.Submit([i](World& target, std::string&)
            {
                (void)target.CreateEntity("ordered-" + std::to_string(i));
                return true;
            }));
        }

        std::size_t processed = 0;
        while (sync.Stats().pending != 0)
            processed += sync.Drain(world, 3);

        Require(processed == commandCount, "Drain budgets lost or duplicated accepted commands.");
        Require(world.EntityCount() == commandCount, "Not every accepted command mutated the world exactly once.");
        Require(sync.Version() == commandCount, "Command completion order produced an unexpected world version.");

        for (const auto expectedId : submittedIds)
        {
            const auto result = sync.TakeResult();
            Require(result && result->transactionId == expectedId,
                "Completion results did not preserve accepted command order.");
            Require(result->status == WorldSyncStatus::Applied,
                "An accepted command disappeared or failed without an observable completion result.");
        }
        Require(!sync.TakeResult(), "A command produced more than one completion result.");
    }

    void TestConflictRetryPreservesCommandOrder()
    {
        World world;
        WorldStateSynchronization<PublishedWorldState> sync(
            [](const World& source, PublishedWorldState& snapshot, std::string&)
            {
                snapshot.entities = source.EntityCount();
                return true;
            });

        const auto firstId = sync.Submit([](World& target, std::string&)
        {
            (void)target.CreateEntity("first");
            return true;
        }, 0);
        const auto retryId = sync.Submit([](World& target, std::string&)
        {
            (void)target.CreateEntity("retried");
            return true;
        }, 0, 1);
        const auto lastId = sync.Submit([](World& target, std::string&)
        {
            (void)target.CreateEntity("last");
            return true;
        });

        Require(sync.Drain(world, 1) == 1, "Initial command was not drained.");
        const auto first = sync.TakeResult();
        Require(first && first->transactionId == firstId &&
            first->status == WorldSyncStatus::Applied,
            "Initial command completion was not reported first.");

        Require(sync.Drain(world, 1) == 1, "Stale command conflict was not processed.");
        Require(!sync.TakeResult(), "A retryable conflict was incorrectly reported as final.");
        Require(sync.Stats().pending == 2 && sync.Stats().conflicts == 1 &&
            sync.Stats().retried == 1,
            "Retry scheduling diagnostics do not reflect the retained command.");

        Require(sync.Drain(world, 1) == 1, "Conflicted command was not retried.");
        const auto retried = sync.TakeResult();
        Require(retried && retried->transactionId == retryId &&
            retried->status == WorldSyncStatus::Applied && retried->retryCount == 1,
            "Retried command did not complete with its original identity and retry count.");

        Require(sync.Drain(world, 1) == 1, "Command after the retry was not drained.");
        const auto last = sync.TakeResult();
        Require(last && last->transactionId == lastId &&
            last->status == WorldSyncStatus::Applied,
            "A later command overtook or disappeared behind a retried command.");
        Require(world.EntityCount() == 3 && sync.Version() == 3,
            "Retry execution duplicated or lost a world mutation.");
        Require(sync.Stats().applied == 3 && sync.Stats().pending == 0,
            "Final retry/application diagnostics are inconsistent.");
    }

    void TestSchedulerIntegration()
    {
        World world;
        SystemScheduler scheduler;
        WorldStateSynchronization<PublishedWorldState> sync(
            [](const World& source, PublishedWorldState& snapshot, std::string&)
            {
                snapshot.entities = source.EntityCount();
                return true;
            });
        const auto token = sync.RegisterWith(scheduler);
        Require(token != 0, "Scheduler registration returned an invalid token.");
        (void)sync.Submit([](World& target, std::string&)
        {
            (void)target.CreateEntity("scheduler-committed");
            return true;
        });
        scheduler.Update(world, 1.0f / 60.0f);
        Require(world.EntityCount() == 1 && sync.Version() == 1,
            "Scheduler did not drain and commit the queued world transaction.");
        Require(sync.ReadSnapshot() && sync.ReadSnapshot()->entities == 1,
            "Scheduler integration did not publish the resulting snapshot.");
    }

    void TestQueueCapacityAndThreadOwnership()
    {
        WorldStateSynchronization<PublishedWorldState> sync(
            [](const World&, PublishedWorldState&, std::string&) { return true; }, 1);
        (void)sync.Submit([](World&, std::string&) { return true; });
        bool capacityRejected = false;
        try { (void)sync.Submit([](World&, std::string&) { return true; }); }
        catch (const std::runtime_error&) { capacityRejected = true; }
        Require(capacityRejected, "Queue capacity did not apply backpressure.");

        World world;
        (void)sync.Drain(world);
        std::atomic<bool> wrongThreadRejected{false};
        std::thread wrongThread([&]
        {
            try { (void)sync.Drain(world); }
            catch (const std::logic_error&) { wrongThreadRejected.store(true); }
        });
        wrongThread.join();
        Require(wrongThreadRejected.load(), "A non-owner thread was allowed to drain the ECS world.");
    }
}

int main()
{
    try
    {
        TestCrossThreadSubmissionAndSnapshotPublication();
        TestOptimisticConflictAndRejectedMutation();
        TestAcceptedCommandsAreNotLostAndCompleteInSequence();
        TestConflictRetryPreservesCommandOrder();
        TestQueueCapacityAndThreadOwnership();
        TestSchedulerIntegration();
        std::cout << "PASS world state synchronization: concurrent producers, ordered delivery, lost-command detection, optimistic conflicts/retries, snapshots, queue bounds, owner-thread enforcement\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL world state synchronization: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
