#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace GPlatform::Scene
{
    enum class WorldSyncStatus : std::uint8_t
    {
        Applied, Conflict, Rejected, Failed
    };

    struct WorldSyncResult
    {
        std::uint64_t transactionId = 0;
        std::uint64_t version = 0;
        std::uint32_t retryCount = 0;
        WorldSyncStatus status = WorldSyncStatus::Rejected;
        std::string error;
        [[nodiscard]] explicit operator bool() const noexcept
        {
            return status == WorldSyncStatus::Applied;
        }
    };

    struct WorldStateSynchronizedEvent
    {
        std::uint64_t transactionId = 0;
        std::uint64_t version = 0;
    };

    struct WorldSyncStats
    {
        std::uint64_t submitted = 0;
        std::uint64_t applied = 0;
        std::uint64_t conflicts = 0;
        std::uint64_t retried = 0;
        std::uint64_t rejected = 0;
        std::size_t pending = 0;
    };

    // Cross-thread producers submit commands; only the world-owning thread drains
    // them. Readers consume immutable, atomically published snapshots without
    // acquiring the ECS world's internal data structures.
    template<class Snapshot>
    class WorldStateSynchronization final
    {
    public:
        using Mutation = std::function<bool(World&, std::string&)>;
        using SnapshotCapture = std::function<bool(const World&, Snapshot&, std::string&)>;

        explicit WorldStateSynchronization(SnapshotCapture capture,
            std::size_t maxPending = 4096)
            : m_capture(std::move(capture)), m_maxPending(maxPending)
        {
            if (!m_capture) throw std::invalid_argument("World synchronization requires a snapshot capture function.");
            if (m_maxPending == 0) throw std::invalid_argument("World synchronization queue capacity must be positive.");
        }

        WorldStateSynchronization(const WorldStateSynchronization&) = delete;
        WorldStateSynchronization& operator=(const WorldStateSynchronization&) = delete;

        // expectedVersion enables optimistic concurrency control. nullopt means
        // apply against the latest committed world version.
        // maxConflictRetries is opt-in. A retry is safe because the mutation has
        // not run when an expected-version conflict is detected. The retried
        // transaction keeps its original queue position and transaction ID.
        [[nodiscard]] std::uint64_t Submit(Mutation mutation,
            std::optional<std::uint64_t> expectedVersion = std::nullopt,
            std::uint32_t maxConflictRetries = 0)
        {
            if (!mutation) throw std::invalid_argument("World synchronization transaction cannot be empty.");
            std::scoped_lock lock(m_mutex);
            if (m_queue.size() >= m_maxPending)
                throw std::runtime_error("World synchronization queue is full.");
            if (m_nextTransaction == 0)
                throw std::overflow_error("World synchronization transaction ID space exhausted.");
            const auto id = m_nextTransaction++;
            m_queue.push_back(Transaction{id, expectedVersion, std::move(mutation),
                maxConflictRetries, 0});
            ++m_stats.submitted;
            m_stats.pending = m_queue.size();
            return id;
        }

        // Must be called from the thread that owns/mutates the supplied ECS World.
        // The first drain pins the owner thread; later drains from another thread fail.
        [[nodiscard]] std::size_t Drain(World& world, std::size_t budget = 256)
        {
            AssertOwnerThread();
            if (m_draining) throw std::logic_error("World synchronization drain cannot be recursive.");
            m_draining = true;
            struct DrainGuard { bool& value; ~DrainGuard() { value = false; } } guard{m_draining};

            std::size_t processed = 0;
            while (processed < budget)
            {
                Transaction transaction;
                {
                    std::scoped_lock lock(m_mutex);
                    if (m_queue.empty()) break;
                    transaction = std::move(m_queue.front());
                    m_queue.pop_front();
                    m_stats.pending = m_queue.size();
                }

                WorldSyncResult result;
                result.transactionId = transaction.id;
                result.version = Version();
                result.retryCount = transaction.retryCount;
                if (transaction.expectedVersion && *transaction.expectedVersion != result.version)
                {
                    result.status = WorldSyncStatus::Conflict;
                    result.error = "World version changed before the transaction could be applied.";
                    std::scoped_lock lock(m_mutex);
                    ++m_stats.conflicts;
                    if (transaction.retriesRemaining > 0)
                    {
                        --transaction.retriesRemaining;
                        ++transaction.retryCount;
                        transaction.expectedVersion = result.version;
                        result.retryCount = transaction.retryCount;
                        try
                        {
                            // Retry at the front: later commands cannot overtake
                            // an earlier command whose optimistic check just conflicted.
                            m_queue.push_front(std::move(transaction));
                            ++m_stats.retried;
                            m_stats.pending = m_queue.size();
                        }
                        catch (const std::exception& exception)
                        {
                            result.status = WorldSyncStatus::Failed;
                            result.error = std::string("Unable to requeue conflicted transaction: ") + exception.what();
                            ++m_stats.rejected;
                            m_results.push_back(std::move(result));
                        }
                    }
                    else
                    {
                        m_results.push_back(std::move(result));
                    }
                    ++processed;
                    continue;
                }

                try
                {
                    std::string error;
                    if (!transaction.mutation(world, error))
                    {
                        result.status = WorldSyncStatus::Rejected;
                        result.error = error.empty() ? "World transaction was rejected." : std::move(error);
                        std::scoped_lock lock(m_mutex);
                        ++m_stats.rejected;
                        m_results.push_back(std::move(result));
                        ++processed;
                        continue;
                    }

                    const auto nextVersion = m_version.fetch_add(1, std::memory_order_acq_rel) + 1;
                    result.version = nextVersion;
                    Snapshot snapshot{};
                    error.clear();
                    if (!m_capture(world, snapshot, error))
                    {
                        result.status = WorldSyncStatus::Failed;
                        result.error = error.empty() ? "World changed, but snapshot publication failed." : std::move(error);
                    }
                    else
                    {
                        m_snapshot.store(std::make_shared<const Snapshot>(std::move(snapshot)),
                            std::memory_order_release);
                        result.status = WorldSyncStatus::Applied;
                        if (Core::EventBus* events = world.GetEventBus())
                        {
                            try { events->Publish(WorldStateSynchronizedEvent{transaction.id, nextVersion}); }
                            catch (...) {}
                        }
                    }
                    std::scoped_lock lock(m_mutex);
                    if (result.status == WorldSyncStatus::Applied) ++m_stats.applied;
                    else ++m_stats.rejected;
                    m_results.push_back(std::move(result));
                }
                catch (const std::exception& exception)
                {
                    result.status = WorldSyncStatus::Failed;
                    result.error = exception.what();
                    std::scoped_lock lock(m_mutex);
                    ++m_stats.rejected;
                    m_results.push_back(std::move(result));
                }
                catch (...)
                {
                    result.status = WorldSyncStatus::Failed;
                    result.error = "Unknown exception while applying world synchronization transaction.";
                    std::scoped_lock lock(m_mutex);
                    ++m_stats.rejected;
                    m_results.push_back(std::move(result));
                }
                ++processed;
            }
            return processed;
        }

        [[nodiscard]] SystemToken RegisterWith(SystemScheduler& scheduler,
            std::size_t perUpdateBudget = 256, int priority = -2000)
        {
            if (perUpdateBudget == 0)
                throw std::invalid_argument("World synchronization update budget must be positive.");
            return scheduler.RegisterSystem("WorldStateSynchronization",
                priority, [this, perUpdateBudget](World& world, float)
                {
                    (void)Drain(world, perUpdateBudget);
                });
        }

        [[nodiscard]] std::shared_ptr<const Snapshot> ReadSnapshot() const noexcept
        {
            return m_snapshot.load(std::memory_order_acquire);
        }

        [[nodiscard]] std::uint64_t Version() const noexcept
        {
            return m_version.load(std::memory_order_acquire);
        }

        [[nodiscard]] WorldSyncStats Stats() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            auto result = m_stats;
            result.pending = m_queue.size();
            return result;
        }

        [[nodiscard]] std::optional<WorldSyncResult> TakeResult()
        {
            std::scoped_lock lock(m_mutex);
            if (m_results.empty()) return std::nullopt;
            auto result = std::move(m_results.front());
            m_results.pop_front();
            return result;
        }

    private:
        struct Transaction
        {
            std::uint64_t id = 0;
            std::optional<std::uint64_t> expectedVersion;
            Mutation mutation;
            std::uint32_t retriesRemaining = 0;
            std::uint32_t retryCount = 0;
        };

        SnapshotCapture m_capture;
        const std::size_t m_maxPending;
        mutable std::mutex m_mutex;
        std::deque<Transaction> m_queue;
        std::deque<WorldSyncResult> m_results;
        WorldSyncStats m_stats;
        std::uint64_t m_nextTransaction = 1;
        std::atomic<std::uint64_t> m_version{0};
        std::atomic<std::shared_ptr<const Snapshot>> m_snapshot{};
        std::optional<std::thread::id> m_ownerThread;
        bool m_draining = false;

        void AssertOwnerThread()
        {
            const auto current = std::this_thread::get_id();
            std::scoped_lock lock(m_mutex);
            if (!m_ownerThread) m_ownerThread = current;
            else if (*m_ownerThread != current)
                throw std::logic_error("World synchronization must be drained by its owning thread.");
        }
    };
}
