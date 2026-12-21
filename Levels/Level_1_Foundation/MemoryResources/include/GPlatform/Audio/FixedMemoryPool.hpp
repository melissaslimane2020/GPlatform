#pragma once

#include "Engine/Memory/IAllocator.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <mutex>
#include <new>
#include <thread>

namespace GPlatform::Audio {

// Fixed-capacity storage for real-time clients. Acquire/Release never allocate,
// never wait on a mutex, and make a bounded number of atomic attempts.
// Initialize/Reset are control-thread operations and require a quiescent pool.
class FixedMemoryPool final {
public:
    static constexpr std::size_t MaxBlocks = 64;

    FixedMemoryPool() noexcept = default;
    ~FixedMemoryPool() { CloseAndRelease(); }

    FixedMemoryPool(const FixedMemoryPool&) = delete;
    FixedMemoryPool& operator=(const FixedMemoryPool&) = delete;
    FixedMemoryPool(FixedMemoryPool&&) = delete;
    FixedMemoryPool& operator=(FixedMemoryPool&&) = delete;

    [[nodiscard]] bool Initialize(std::size_t blockSize, std::size_t blockCount,
        std::size_t alignment = alignof(std::max_align_t)) noexcept {
        return InitializeInternal(blockSize, blockCount, alignment, nullptr);
    }

    // The injected allocator owns only the backing block. It must outlive this
    // pool and must be safe to call from the control thread.
    [[nodiscard]] bool Initialize(std::size_t blockSize, std::size_t blockCount,
        std::size_t alignment, Engine::IAllocator& upstream) noexcept {
        return InitializeInternal(blockSize, blockCount, alignment, &upstream);
    }

    // Returns nullptr on exhaustion or bounded contention. Never falls back to heap.
    [[nodiscard]] void* TryAcquire() noexcept {
        if (!EnterOperation()) return nullptr;
        if (m_storage == nullptr) {
            LeaveOperation();
            return nullptr;
        }

        const std::uint64_t validMask = ValidMask();
        std::uint64_t observed = m_used.load(std::memory_order_relaxed);
        for (std::size_t attempt = 0; attempt < MaxBlocks; ++attempt) {
            const std::uint64_t available = validMask & ~observed;
            if (available == 0) {
                LeaveOperation();
                return nullptr;
            }
            std::size_t index = 0;
            while (((available >> index) & 1u) == 0u) ++index;
            const std::uint64_t desired = observed | (std::uint64_t{1} << index);
            if (m_used.compare_exchange_weak(observed, desired,
                std::memory_order_acquire, std::memory_order_relaxed)) {
                void* block = m_storage + index * m_stride;
                LeaveOperation();
                return block;
            }
        }

        LeaveOperation();
        return nullptr;
    }

    // Foreign pointers, interior pointers, duplicate releases, and concurrent
    // Reset/Initialize attempts are rejected without blocking.
    [[nodiscard]] bool Release(void* block) noexcept {
        if (block == nullptr || !EnterOperation()) return false;
        if (m_storage == nullptr) {
            LeaveOperation();
            return false;
        }

        const auto address = reinterpret_cast<std::uintptr_t>(block);
        const auto base = reinterpret_cast<std::uintptr_t>(m_storage);
        if (address < base) {
            LeaveOperation();
            return false;
        }
        const std::uintptr_t offset = address - base;
        if (offset >= m_stride * m_capacity || offset % m_stride != 0) {
            LeaveOperation();
            return false;
        }

        const std::size_t index = static_cast<std::size_t>(offset / m_stride);
        const std::uint64_t bit = std::uint64_t{1} << index;
        std::uint64_t observed = m_used.load(std::memory_order_relaxed);
        for (std::size_t attempt = 0; attempt < MaxBlocks; ++attempt) {
            if ((observed & bit) == 0) {
                LeaveOperation();
                return false;
            }
            if (m_used.compare_exchange_weak(observed, observed & ~bit,
                std::memory_order_release, std::memory_order_relaxed)) {
                LeaveOperation();
                return true;
            }
        }

        LeaveOperation();
        return false;
    }

    [[nodiscard]] bool Contains(const void* block) const noexcept {
        if (block == nullptr || !EnterOperation()) return false;
        const bool result = ContainsWhileEntered(block);
        LeaveOperation();
        return result;
    }

    [[nodiscard]] std::size_t Capacity() const noexcept {
        if (!EnterOperation()) return 0;
        const auto result = m_capacity;
        LeaveOperation();
        return result;
    }

    [[nodiscard]] std::size_t BlockSize() const noexcept {
        if (!EnterOperation()) return 0;
        const auto result = m_blockSize;
        LeaveOperation();
        return result;
    }

    [[nodiscard]] std::size_t Alignment() const noexcept {
        if (!EnterOperation()) return 0;
        const auto result = m_alignment;
        LeaveOperation();
        return result;
    }

    [[nodiscard]] std::size_t UsedBlocks() const noexcept {
        if (!EnterOperation()) return 0;
        const auto result = CountBits(m_used.load(std::memory_order_acquire));
        LeaveOperation();
        return result;
    }

    [[nodiscard]] std::size_t AvailableBlocks() const noexcept {
        if (!EnterOperation()) return 0;
        const auto used = CountBits(m_used.load(std::memory_order_acquire));
        const auto result = m_capacity - used;
        LeaveOperation();
        return result;
    }

    [[nodiscard]] bool IsInitialized() const noexcept {
        if (!EnterOperation()) return false;
        const bool result = m_storage != nullptr;
        LeaveOperation();
        return result;
    }

    // Reset closes the operation gate only when no callback operation is active.
    // It refuses to free storage while any block remains checked out.
    [[nodiscard]] bool Reset() noexcept {
        std::lock_guard controlLock(m_controlMutex);
        std::uint64_t expected = 0;
        if (!m_operationGate.compare_exchange_strong(expected, ClosedBit,
            std::memory_order_acq_rel, std::memory_order_acquire)) return false;

        if (m_used.load(std::memory_order_acquire) != 0) {
            m_operationGate.store(0, std::memory_order_release);
            return false;
        }

        ReleaseStorage();
        m_stride = m_blockSize = m_alignment = m_capacity = 0;
        m_used.store(0, std::memory_order_relaxed);
        m_operationGate.store(0, std::memory_order_release);
        return true;
    }

private:
    static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63;
    static constexpr std::uint64_t ActiveMask = ClosedBit - 1;

    [[nodiscard]] bool EnterOperation() const noexcept {
        auto observed = m_operationGate.load(std::memory_order_relaxed);
        for (std::size_t attempt = 0; attempt < MaxBlocks; ++attempt) {
            if ((observed & ClosedBit) != 0 || (observed & ActiveMask) == ActiveMask)
                return false;
            if (m_operationGate.compare_exchange_weak(observed, observed + 1,
                std::memory_order_acquire, std::memory_order_relaxed)) return true;
        }
        return false;
    }

    void LeaveOperation() const noexcept {
        m_operationGate.fetch_sub(1, std::memory_order_release);
    }

    [[nodiscard]] static std::size_t CountBits(std::uint64_t bits) noexcept {
        std::size_t count = 0;
        while (bits != 0) { bits &= bits - 1; ++count; }
        return count;
    }

    [[nodiscard]] bool ContainsWhileEntered(const void* block) const noexcept {
        if (m_storage == nullptr) return false;
        const auto address = reinterpret_cast<std::uintptr_t>(block);
        const auto base = reinterpret_cast<std::uintptr_t>(m_storage);
        if (address < base) return false;
        const auto offset = address - base;
        return offset < m_stride * m_capacity && offset % m_stride == 0;
    }

    [[nodiscard]] std::uint64_t ValidMask() const noexcept {
        return m_capacity == MaxBlocks ? std::numeric_limits<std::uint64_t>::max()
            : ((std::uint64_t{1} << m_capacity) - 1);
    }

    [[nodiscard]] bool InitializeInternal(std::size_t blockSize,
        std::size_t blockCount, std::size_t alignment,
        Engine::IAllocator* upstream) noexcept {
        std::lock_guard controlLock(m_controlMutex);
        if (blockSize == 0 || blockCount == 0 || blockCount > MaxBlocks ||
            alignment < alignof(void*) || (alignment & (alignment - 1)) != 0)
            return false;
        if (blockSize > std::numeric_limits<std::size_t>::max() - (alignment - 1))
            return false;
        const std::size_t stride = (blockSize + alignment - 1) & ~(alignment - 1);
        if (stride > std::numeric_limits<std::size_t>::max() / blockCount)
            return false;

        std::uint64_t expected = 0;
        if (!m_operationGate.compare_exchange_strong(expected, ClosedBit,
            std::memory_order_acq_rel, std::memory_order_acquire)) return false;
        if (m_storage != nullptr) {
            m_operationGate.store(0, std::memory_order_release);
            return false;
        }

        const std::size_t bytes = stride * blockCount;
        void* storage = nullptr;
        try {
            storage = upstream
                ? upstream->allocate(bytes, alignment)
                : ::operator new(bytes, std::align_val_t(alignment), std::nothrow);
        } catch (...) {
            storage = nullptr;
        }
        if (storage == nullptr) {
            m_operationGate.store(0, std::memory_order_release);
            return false;
        }

        m_storage = static_cast<std::byte*>(storage);
        m_stride = stride;
        m_blockSize = blockSize;
        m_alignment = alignment;
        m_capacity = blockCount;
        m_upstream = upstream;
        m_used.store(0, std::memory_order_release);
        m_operationGate.store(0, std::memory_order_release);
        return true;
    }

    void ReleaseStorage() noexcept {
        if (m_storage == nullptr) return;
        if (m_upstream) {
            m_upstream->deallocate(m_storage, m_stride * m_capacity, m_alignment);
        } else {
            ::operator delete(m_storage, std::align_val_t(m_alignment));
        }
        m_storage = nullptr;
        m_upstream = nullptr;
    }

    void CloseAndRelease() noexcept {
        std::lock_guard controlLock(m_controlMutex);
        m_operationGate.fetch_or(ClosedBit, std::memory_order_acq_rel);
        while ((m_operationGate.load(std::memory_order_acquire) & ActiveMask) != 0)
            std::this_thread::yield();
        // Destroying a pool with checked-out blocks would invalidate client
        // pointers. Reset() reports this condition; destruction fails fast
        // instead of silently freeing memory still owned by a client.
        if (m_used.load(std::memory_order_acquire) != 0)
            std::terminate();
        ReleaseStorage();
        m_stride = m_blockSize = m_alignment = m_capacity = 0;
        m_used.store(0, std::memory_order_relaxed);
    }

    std::byte* m_storage{};
    std::size_t m_stride{};
    std::size_t m_blockSize{};
    std::size_t m_alignment{};
    std::size_t m_capacity{};
    Engine::IAllocator* m_upstream{};
    std::mutex m_controlMutex; // control-thread serialization; never touched by callback operations
    std::atomic<std::uint64_t> m_used{0};
    mutable std::atomic<std::uint64_t> m_operationGate{0};
};

static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
    "FixedMemoryPool requires lock-free 64-bit atomics on the target platform");

} // namespace GPlatform::Audio
