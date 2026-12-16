#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>

namespace GPlatform::Audio {

// A fixed-block arena. Initialize/Reset are control-thread operations; TryAcquire
// and Release are bounded, allocation-free operations suitable for callback use.
// The pool supports up to 64 blocks so its ownership state fits one lock-free word.
class FixedMemoryPool final {
public:
    static constexpr std::size_t MaxBlocks = 64;

    FixedMemoryPool() noexcept = default;
    ~FixedMemoryPool() {
        if (m_storage != nullptr) ::operator delete(m_storage, std::align_val_t(m_alignment));
    }

    FixedMemoryPool(const FixedMemoryPool&) = delete;
    FixedMemoryPool& operator=(const FixedMemoryPool&) = delete;
    FixedMemoryPool(FixedMemoryPool&&) = delete;
    FixedMemoryPool& operator=(FixedMemoryPool&&) = delete;

    // Must be called off the audio callback. alignment must be a power of two.
    [[nodiscard]] bool Initialize(std::size_t blockSize, std::size_t blockCount,
        std::size_t alignment = alignof(std::max_align_t)) noexcept {
        if (m_storage != nullptr || blockSize == 0 || blockCount == 0 ||
            blockCount > MaxBlocks || alignment < alignof(void*) ||
            (alignment & (alignment - 1)) != 0) return false;

        if (blockSize > std::numeric_limits<std::size_t>::max() - (alignment - 1)) return false;
        const std::size_t stride = (blockSize + alignment - 1) & ~(alignment - 1);
        if (stride > std::numeric_limits<std::size_t>::max() / blockCount) return false;
        const std::size_t bytes = stride * blockCount;
        void* storage = ::operator new(bytes, std::align_val_t(alignment), std::nothrow);
        if (storage == nullptr) return false;

        m_storage = static_cast<std::byte*>(storage);
        m_stride = stride;
        m_blockSize = blockSize;
        m_alignment = alignment;
        m_capacity = blockCount;
        m_used.store(0, std::memory_order_release);
        return true;
    }

    // Returns nullptr on exhaustion or bounded contention. Never falls back to the heap.
    [[nodiscard]] void* TryAcquire() noexcept {
        if (m_storage == nullptr) return nullptr;
        const std::uint64_t validMask = ValidMask();
        std::uint64_t observed = m_used.load(std::memory_order_relaxed);
        for (std::size_t attempt = 0; attempt < MaxBlocks; ++attempt) {
            const std::uint64_t available = validMask & ~observed;
            if (available == 0) return nullptr;
            std::size_t index = 0;
            while (((available >> index) & 1u) == 0u) ++index;
            const std::uint64_t desired = observed | (std::uint64_t{1} << index);
            if (m_used.compare_exchange_weak(observed, desired,
                std::memory_order_acquire, std::memory_order_relaxed)) {
                return m_storage + index * m_stride;
            }
        }
        return nullptr;
    }

    // Rejects foreign pointers, interior pointers, and duplicate releases.
    [[nodiscard]] bool Release(void* block) noexcept {
        if (m_storage == nullptr || block == nullptr) return false;
        const auto address = reinterpret_cast<std::uintptr_t>(block);
        const auto base = reinterpret_cast<std::uintptr_t>(m_storage);
        if (address < base) return false;
        const std::uintptr_t offset = address - base;
        if (offset >= m_stride * m_capacity || offset % m_stride != 0) return false;
        const std::size_t index = static_cast<std::size_t>(offset / m_stride);
        const std::uint64_t bit = std::uint64_t{1} << index;
        std::uint64_t observed = m_used.load(std::memory_order_relaxed);
        for (std::size_t attempt = 0; attempt < MaxBlocks; ++attempt) {
            if ((observed & bit) == 0) return false;
            if (m_used.compare_exchange_weak(observed, observed & ~bit,
                std::memory_order_release, std::memory_order_relaxed)) return true;
        }
        return false;
    }

    [[nodiscard]] bool Contains(const void* block) const noexcept {
        if (m_storage == nullptr || block == nullptr) return false;
        const auto address = reinterpret_cast<std::uintptr_t>(block);
        const auto base = reinterpret_cast<std::uintptr_t>(m_storage);
        if (address < base) return false;
        const std::uintptr_t offset = address - base;
        return offset < m_stride * m_capacity && offset % m_stride == 0;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept { return m_capacity; }
    [[nodiscard]] std::size_t BlockSize() const noexcept { return m_blockSize; }
    [[nodiscard]] std::size_t Alignment() const noexcept { return m_alignment; }
    [[nodiscard]] std::size_t UsedBlocks() const noexcept {
        std::uint64_t bits = m_used.load(std::memory_order_acquire);
        std::size_t count = 0;
        while (bits != 0) { bits &= bits - 1; ++count; }
        return count;
    }
    [[nodiscard]] std::size_t AvailableBlocks() const noexcept {
        return m_capacity - UsedBlocks();
    }
    [[nodiscard]] bool IsInitialized() const noexcept { return m_storage != nullptr; }

    // Refuses to release backing storage while any block is still checked out.
    [[nodiscard]] bool Reset() noexcept {
        if (m_storage == nullptr) return true;
        if (m_used.load(std::memory_order_acquire) != 0) return false;
        ::operator delete(m_storage, std::align_val_t(m_alignment));
        m_storage = nullptr;
        m_stride = m_blockSize = m_alignment = m_capacity = 0;
        m_used.store(0, std::memory_order_relaxed);
        return true;
    }

private:
    [[nodiscard]] std::uint64_t ValidMask() const noexcept {
        return m_capacity == MaxBlocks ? std::numeric_limits<std::uint64_t>::max()
            : ((std::uint64_t{1} << m_capacity) - 1);
    }

    std::byte* m_storage = nullptr;
    std::size_t m_stride = 0;
    std::size_t m_blockSize = 0;
    std::size_t m_alignment = 0;
    std::size_t m_capacity = 0;
    std::atomic<std::uint64_t> m_used{0};
};

static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
    "FixedMemoryPool requires lock-free 64-bit atomics on the target platform");

} // namespace GPlatform::Audio
