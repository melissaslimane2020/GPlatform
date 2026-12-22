#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace GPlatform::Audio::Detail {

// Bounded Vyukov-style MPSC ring: any number of concurrent producers, exactly
// one consumer. This is a bounded low-wait handoff, not a promise of lock-free
// system-wide progress: a producer preempted after reserving the head slot can
// temporarily hold up FIFO consumption. TryPop never waits or skips that slot.
//
// Memory-order contract:
// - enqueuePosition CAS is relaxed: it allocates unique reservation tickets only.
// - Producer sequence acquire observes the consumer's release when that slot
//   became reusable; payload is then written before sequence.store(release).
// - Consumer sequence.load(acquire) observes the producer's published payload;
//   after copying, sequence.store(release) makes the slot reusable.
// - dequeuePosition is single-consumer-owned and relaxed; ApproximateSize() is
//   diagnostic only and never a correctness gate.
// Initialize/Reset require all producers and the consumer to be quiescent.
template <typename T, std::size_t MaxCapacity>
class BoundedMpscQueue final {
    static_assert(std::is_trivially_copyable_v<T>, "Audio commands must be trivially copyable.");
    static_assert(MaxCapacity >= 2 && (MaxCapacity & (MaxCapacity - 1)) == 0,
        "Maximum queue capacity must be a power of two.");
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
        "The audio command queue requires lock-free 64-bit atomics.");
    static_assert(std::atomic<std::size_t>::is_always_lock_free,
        "The audio command queue requires lock-free size_t atomics.");

    struct Slot {
        std::atomic<std::uint64_t> sequence{0};
        T value{};
    };

public:
    enum class PushResult : std::uint8_t { Accepted, Full, Contended, NotInitialized };

    // Lifecycle operation: call before publishing the queue to participants.
    [[nodiscard]] bool Initialize(std::size_t capacity) noexcept {
        if (m_initialized.load(std::memory_order_acquire) || capacity < 2 ||
            capacity > MaxCapacity || (capacity & (capacity - 1)) != 0) return false;
        m_capacity.store(capacity, std::memory_order_relaxed);
        m_mask = capacity - 1;
        for (std::size_t i = 0; i < capacity; ++i)
            m_slots[i].sequence.store(static_cast<std::uint64_t>(i), std::memory_order_relaxed);
        m_enqueuePosition.store(0, std::memory_order_relaxed);
        m_dequeuePosition.store(0, std::memory_order_relaxed);
        m_initialized.store(true, std::memory_order_release);
        return true;
    }

    // Each producer call performs at most MaxProducerAttempts reservation CAS
    // attempts. Full/Contended are immediate outcomes; callers choose whether
    // to retry on their own non-real-time thread. Never spin until accepted here.
    [[nodiscard]] PushResult TryPush(const T& value) noexcept {
        return TryPushWith([&value](T& slotValue) noexcept { slotValue = value; });
    }

    // The populate callback runs only after a slot has been reserved and before
    // release-publication. This lets multi-lane users assign a global sequence
    // without creating gaps for Full/Contended attempts.
    template <typename Populate>
    [[nodiscard]] PushResult TryPushWith(Populate&& populate) noexcept {
        if (!m_initialized.load(std::memory_order_acquire)) return PushResult::NotInitialized;
        std::uint64_t position = m_enqueuePosition.load(std::memory_order_relaxed);
        for (std::size_t attempt = 0; attempt < MaxProducerAttempts; ++attempt) {
            Slot& slot = m_slots[static_cast<std::size_t>(position) & m_mask];
            const std::uint64_t sequence = slot.sequence.load(std::memory_order_acquire);
            const std::uint64_t difference = sequence - position;
            if (difference == 0) {
                if (m_enqueuePosition.compare_exchange_weak(position, position + 1,
                    std::memory_order_relaxed, std::memory_order_relaxed)) {
                    populate(slot.value);
                    slot.sequence.store(position + 1, std::memory_order_release);
                    return PushResult::Accepted;
                }
            } else if (difference > (std::numeric_limits<std::uint64_t>::max)() / 2) {
                return PushResult::Full;
            } else {
                position = m_enqueuePosition.load(std::memory_order_relaxed);
            }
        }
        return PushResult::Contended;
    }

    // Read the current published head without releasing its slot. The single
    // consumer may use this to merge multiple bounded priority lanes by sequence.
    [[nodiscard]] bool TryPeek(T& value) const noexcept {
        if (!m_initialized.load(std::memory_order_acquire)) return false;
        const std::uint64_t position = m_dequeuePosition.load(std::memory_order_relaxed);
        const Slot& slot = m_slots[static_cast<std::size_t>(position) & m_mask];
        if (slot.sequence.load(std::memory_order_acquire) != position + 1) return false;
        value = slot.value;
        return true;
    }

    // Exactly one consumer may call TryPop. An unpublished head reservation is
    // treated as temporarily unavailable; the consumer never waits for it and
    // returns false so the real-time caller can finish the current audio block.
    [[nodiscard]] bool TryPop(T& value) noexcept {
        if (!m_initialized.load(std::memory_order_acquire)) return false;
        const std::uint64_t position = m_dequeuePosition.load(std::memory_order_relaxed);
        Slot& slot = m_slots[static_cast<std::size_t>(position) & m_mask];
        const std::uint64_t sequence = slot.sequence.load(std::memory_order_acquire);
        if (sequence != position + 1) return false;
        value = slot.value;
        slot.sequence.store(position + static_cast<std::uint64_t>(m_capacity.load(std::memory_order_relaxed)), std::memory_order_release);
        m_dequeuePosition.store(position + 1, std::memory_order_relaxed);
        return true;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept { return m_capacity.load(std::memory_order_acquire); }

    // Diagnostic snapshot only. Concurrent reservations/publications mean this
    // value is approximate and must not be used for admission or correctness.
    [[nodiscard]] std::size_t ApproximateSize() const noexcept {
        const std::uint64_t write = m_enqueuePosition.load(std::memory_order_acquire);
        const std::uint64_t read = m_dequeuePosition.load(std::memory_order_acquire);
        const std::uint64_t depth = write >= read ? write - read : 0;
        const std::size_t capacity = m_capacity.load(std::memory_order_acquire);
        return static_cast<std::size_t>(depth > capacity ? capacity : depth);
    }

    [[nodiscard]] bool IsInitialized() const noexcept {
        return m_initialized.load(std::memory_order_acquire);
    }

    // Call only after producers and the audio consumer have been stopped.
    void Reset() noexcept {
        m_initialized.store(false, std::memory_order_release);
        m_capacity.store(0, std::memory_order_release);
        m_mask = 0;
        m_enqueuePosition.store(0, std::memory_order_relaxed);
        m_dequeuePosition.store(0, std::memory_order_relaxed);
    }

private:
    static constexpr std::size_t MaxProducerAttempts = 64;
    std::array<Slot, MaxCapacity> m_slots{};
    std::atomic<std::uint64_t> m_enqueuePosition{0};
    std::atomic<std::uint64_t> m_dequeuePosition{0};
    std::atomic<bool> m_initialized{false};
    std::atomic<std::size_t> m_capacity{0};
    std::size_t m_mask = 0;
};

} // namespace GPlatform::Audio::Detail
