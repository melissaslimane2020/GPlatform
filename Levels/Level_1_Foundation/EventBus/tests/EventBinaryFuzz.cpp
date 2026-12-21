#include <GPlatform/Events/Events.hpp>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using namespace GPlatform::Events;
using namespace GPlatform::Events::Distributed;

namespace {
std::filesystem::path NewPath(const char* suffix) {
    static std::atomic<std::uint64_t> sequence{0};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
        (std::string("gplatform-event-fuzz-") + std::to_string(tick) + "-" +
         std::to_string(sequence.fetch_add(1, std::memory_order_relaxed)) + suffix);
}

void RemoveArtifacts(const std::filesystem::path& path,
                     const std::filesystem::path& backup = {}) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    auto lock = path;
    lock += ".lock";
    std::filesystem::remove(lock, ignored);
    if (!backup.empty()) std::filesystem::remove(backup, ignored);
}

void FuzzJournalScanner(const std::uint8_t* data, std::size_t size) {
    const auto path = NewPath("-scan.journal");
    std::filesystem::path backup;
    try {
        {
            std::ofstream output(path, std::ios::binary | std::ios::trunc);
            if (size != 0) output.write(reinterpret_cast<const char*>(data),
                                        static_cast<std::streamsize>(size));
        }
        {
            EventJournal journal(path);
            backup = journal.LastRecoveryReport().backupPath;
            std::string error;
            (void)journal.Replay([](const JournalRecord&) { return true; }, error);
        }
    } catch (const std::runtime_error&) {
        // Invalid headers, CRC mismatches and non-contiguous sequences are expected.
    }
    RemoveArtifacts(path, backup);
}

void FuzzOutboxRecord(const std::uint8_t* data, std::size_t size) {
    const auto path = NewPath("-outbox.journal");
    try {
        {
            EventJournal journal(path);
            const auto payload = std::span<const std::byte>(
                reinterpret_cast<const std::byte*>(data), size);
            (void)journal.Append("OutboxPut", payload);
        }
        try {
            EventOutbox outbox(path);
            (void)outbox.Pending();
        } catch (const std::runtime_error&) {
            // Arbitrary OutboxPut payloads are normally rejected by the decoder.
        }
    } catch (const std::runtime_error&) {
        // Storage failures are not input-dependent parser findings.
    }
    RemoveArtifacts(path);
}
}

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    // Keep each testcase bounded so the fuzzer explores parser states rather than
    // spending its budget allocating multi-megabyte payloads or journal files.
    if (size > 1024u * 1024u) return 0;

    const auto bytes = std::span<const std::byte>(
        reinterpret_cast<const std::byte*>(data), size);

    FrameHeader frameHeader;
    std::span<const std::byte> framePayload;
    (void)DecodeFrame(bytes, frameHeader, framePayload, 1024u * 1024u);

    EventEnvelope envelope;
    (void)DecodeEventEnvelope(bytes, envelope, 1024u * 1024u);

    ProcessingAcknowledgement acknowledgement;
    (void)DecodeAcknowledgement(bytes, acknowledgement, 1024u * 1024u);

    FuzzJournalScanner(data, size);
    FuzzOutboxRecord(data, size);
    return 0;
}
