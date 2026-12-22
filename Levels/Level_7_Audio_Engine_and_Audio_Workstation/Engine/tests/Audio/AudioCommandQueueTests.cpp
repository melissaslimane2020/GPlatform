#include "GPlatform/Audio/AudioCommandQueue.hpp"

#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <type_traits>
#include <vector>

namespace {
struct TestCommand {
    std::uint32_t producer = 0;
    std::uint32_t sequence = 0;
};
static_assert(std::is_trivially_copyable_v<TestCommand>);

void TestCapacityAndWraparound() {
    GPlatform::Audio::Detail::BoundedMpscQueue<TestCommand, 16> queue;
    assert(queue.Initialize(2));
    assert(queue.Capacity() == 2);
    assert(queue.TryPush({0, 1}) == decltype(queue)::PushResult::Accepted);
    assert(queue.TryPush({0, 2}) == decltype(queue)::PushResult::Accepted);
    assert(queue.TryPush({0, 3}) == decltype(queue)::PushResult::Full);
    TestCommand command{};
    assert(queue.TryPeek(command) && command.sequence == 1);
    assert(queue.ApproximateSize() == 2);
    assert(queue.TryPop(command) && command.sequence == 1);
    assert(queue.TryPop(command) && command.sequence == 2);
    assert(!queue.TryPop(command));
    for (std::uint32_t i = 0; i < 1000; ++i) {
        assert(queue.TryPush({0, i + 3}) == decltype(queue)::PushResult::Accepted);
        assert(queue.TryPop(command) && command.sequence == i + 3);
    }
    queue.Reset();
    assert(!queue.IsInitialized());
}

void TestPopulateRunsOnlyAfterReservation() {
    GPlatform::Audio::Detail::BoundedMpscQueue<TestCommand, 8> queue;
    assert(queue.Initialize(2));
    std::uint32_t nextSequence = 0;
    auto populate = [&nextSequence](TestCommand& command) noexcept {
        command.sequence = ++nextSequence;
    };
    assert(queue.TryPushWith(populate) == decltype(queue)::PushResult::Accepted);
    assert(queue.TryPushWith(populate) == decltype(queue)::PushResult::Accepted);
    assert(queue.TryPushWith(populate) == decltype(queue)::PushResult::Full);
    assert(nextSequence == 2); // A failed admission must not consume a global sequence.
    TestCommand command{};
    assert(queue.TryPop(command) && command.sequence == 1);
    assert(queue.TryPop(command) && command.sequence == 2);
    queue.Reset();
}

void TestConcurrentMpscPublication() {
    constexpr std::uint32_t ProducerCount = 4;
    constexpr std::uint32_t CommandsPerProducer = 5000;
    constexpr std::uint64_t TotalCommands =
        static_cast<std::uint64_t>(ProducerCount) * CommandsPerProducer;

    GPlatform::Audio::Detail::BoundedMpscQueue<TestCommand, 1024> queue;
    assert(queue.Initialize(256));
    std::atomic<bool> failed{false};
    std::vector<std::uint32_t> lastSequence(ProducerCount, 0);

    std::thread consumer([&] {
        std::uint64_t consumed = 0;
        while (consumed < TotalCommands && !failed.load(std::memory_order_acquire)) {
            TestCommand command{};
            if (!queue.TryPop(command)) {
                std::this_thread::yield();
                continue;
            }
            if (command.producer >= ProducerCount ||
                command.sequence != lastSequence[command.producer] + 1) {
                failed.store(true, std::memory_order_release);
                break;
            }
            lastSequence[command.producer] = command.sequence;
            ++consumed;
        }
        if (consumed != TotalCommands)
            failed.store(true, std::memory_order_release);
    });

    std::array<std::thread, ProducerCount> producers;
    for (std::uint32_t producer = 0; producer < ProducerCount; ++producer) {
        producers[producer] = std::thread([&, producer] {
            for (std::uint32_t sequence = 1; sequence <= CommandsPerProducer; ++sequence) {
                if (failed.load(std::memory_order_acquire)) return;
                const TestCommand command{producer, sequence};
                for (;;) {
                    if (failed.load(std::memory_order_acquire)) return;
                    const auto result = queue.TryPush(command);
                    if (result == decltype(queue)::PushResult::Accepted) break;
                    if (result != decltype(queue)::PushResult::Full &&
                        result != decltype(queue)::PushResult::Contended) {
                        failed.store(true, std::memory_order_release);
                        return;
                    }
                    std::this_thread::yield();
                }
            }
        });
    }

    for (auto& producer : producers) producer.join();
    consumer.join();
    assert(!failed.load(std::memory_order_acquire));
    for (const auto sequence : lastSequence) assert(sequence == CommandsPerProducer);
    assert(queue.ApproximateSize() == 0);
    queue.Reset();
}
} // namespace

int main() {
    TestCapacityAndWraparound();
    TestPopulateRunsOnlyAfterReservation();
    TestConcurrentMpscPublication();
    return 0;
}
