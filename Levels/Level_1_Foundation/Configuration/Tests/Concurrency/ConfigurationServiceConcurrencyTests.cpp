#include "GPlatform/Configuration/ConfigurationService.hpp"

#include <atomic>
#include <cassert>
#include <cstdint>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace GPlatform::Configuration;

namespace {
constexpr int kWriterCount = 8;
constexpr int kWritesPerWriter = 150;

void DefineCounter(ConfigurationService& service, int index) {
    ConfigurationRule rule;
    rule.path = ConfigurationPath::Parse("concurrency.writer_" + std::to_string(index)).Value();
    rule.expected_type = "integer";
    rule.minimum = 0.0;
    rule.maximum = static_cast<double>(kWritesPerWriter);
    assert(service.Define(std::move(rule)));
}

void TestConcurrentWritesAndConsistentSnapshots() {
    ConfigurationService service;
    for (int i = 0; i < kWriterCount; ++i) DefineCounter(service, i);

    std::atomic<int> writersFinished{0};
    std::atomic<bool> readerFailed{false};
    std::vector<std::thread> readers;
    for (int readerIndex = 0; readerIndex < 2; ++readerIndex) {
        readers.emplace_back([&] {
            std::uint64_t previousRevision = 0;
            while (writersFinished.load(std::memory_order_acquire) != kWriterCount) {
                const auto snapshot = service.Snapshot();
                if (snapshot.revision < previousRevision) {
                    readerFailed.store(true, std::memory_order_relaxed);
                    break;
                }
                previousRevision = snapshot.revision;

                // A writer may not have published its first value yet. An absent
                // key is a valid early snapshot; every value that is present must
                // nevertheless be a complete, in-range integer (never a torn write).
                for (const auto& [key, value] : snapshot.values) {
                    (void)key;
                    const auto* count = std::get_if<std::int64_t>(&value.Data());
                    if (!count || *count < 1 || *count > kWritesPerWriter) {
                        readerFailed.store(true, std::memory_order_relaxed);
                        break;
                    }
                }
                if (readerFailed.load(std::memory_order_relaxed)) break;
                std::this_thread::yield();
            }
        });
    }

    std::vector<std::thread> writers;
    for (int writerIndex = 0; writerIndex < kWriterCount; ++writerIndex) {
        writers.emplace_back([&, writerIndex] {
            const auto path = ConfigurationPath::Parse(
                "concurrency.writer_" + std::to_string(writerIndex)).Value();
            for (int value = 1; value <= kWritesPerWriter; ++value) {
                const auto result = service.Set(path, ConfigurationValue(
                    static_cast<std::int64_t>(value)));
                if (!result) readerFailed.store(true, std::memory_order_relaxed);
            }
            writersFinished.fetch_add(1, std::memory_order_release);
        });
    }

    for (auto& writer : writers) writer.join();
    for (auto& reader : readers) reader.join();

    assert(!readerFailed.load(std::memory_order_relaxed));
    const auto finalSnapshot = service.Snapshot();
    assert(finalSnapshot.revision ==
        static_cast<std::uint64_t>(kWriterCount * kWritesPerWriter));
    assert(finalSnapshot.values.size() == static_cast<std::size_t>(kWriterCount));

    for (int writerIndex = 0; writerIndex < kWriterCount; ++writerIndex) {
        const auto key = "concurrency.writer_" + std::to_string(writerIndex);
        const auto found = finalSnapshot.values.find(key);
        assert(found != finalSnapshot.values.end());
        const auto* value = std::get_if<std::int64_t>(&found->second.Data());
        assert(value && *value == kWritesPerWriter);
        const auto direct = service.Get(ConfigurationPath::Parse(key).Value());
        assert(direct && *direct == found->second);
    }
}
}

int main() {
    TestConcurrentWritesAndConsistentSnapshots();
    return 0;
}
