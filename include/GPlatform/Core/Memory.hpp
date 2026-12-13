#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    // Fast frame/scope allocator. Individual deallocation is intentionally unsupported.
    class LinearArena final
    {
    public:
        explicit LinearArena(std::size_t capacity)
            : m_capacity(capacity), m_memory(static_cast<std::byte*>(
                ::operator new(capacity, std::align_val_t{alignof(std::max_align_t)}))) {}
        ~LinearArena() { ::operator delete(m_memory, std::align_val_t{alignof(std::max_align_t)}); }

        LinearArena(const LinearArena&) = delete;
        LinearArena& operator=(const LinearArena&) = delete;

        void* Allocate(std::size_t bytes, std::size_t alignment = alignof(std::max_align_t))
        {
            if (alignment == 0 || (alignment & (alignment - 1)) != 0)
                throw std::invalid_argument("Arena alignment must be a non-zero power of two");
            void* current = m_memory + m_offset;
            std::size_t space = m_capacity - m_offset;
            void* aligned = std::align(alignment, bytes, current, space);
            if (!aligned) throw std::bad_alloc();
            const auto* begin = static_cast<const std::byte*>(aligned);
            m_offset = static_cast<std::size_t>(begin - m_memory) + bytes;
            return aligned;
        }

        template<class T, class... Args>
        T* Create(Args&&... args)
        {
            return ::new (Allocate(sizeof(T), alignof(T))) T(std::forward<Args>(args)...);
        }

        void Reset() noexcept { m_offset = 0; }
        [[nodiscard]] std::size_t Used() const noexcept { return m_offset; }
        [[nodiscard]] std::size_t Capacity() const noexcept { return m_capacity; }
        [[nodiscard]] std::size_t Available() const noexcept { return m_capacity - m_offset; }

    private:
        std::size_t m_capacity = 0;
        std::size_t m_offset = 0;
        std::byte* m_memory = nullptr;
    };

    // Fixed-size block allocator. Returned storage is aligned for max_align_t.
    class PoolAllocator final
    {
        struct FreeNode { FreeNode* next; };

    public:
        PoolAllocator(std::size_t blockSize, std::size_t blockCount)
            : m_blockSize(Align(std::max(blockSize, sizeof(FreeNode)))),
              m_blockCount(blockCount),
              m_allocated(blockCount, false),
              m_memory(static_cast<std::byte*>(::operator new(
                  m_blockSize * blockCount, std::align_val_t{alignof(std::max_align_t)})))
        {
            for (std::size_t i = 0; i < blockCount; ++i)
            {
                auto* node = reinterpret_cast<FreeNode*>(m_memory + i * m_blockSize);
                node->next = m_free;
                m_free = node;
            }
        }

        ~PoolAllocator() { ::operator delete(m_memory, std::align_val_t{alignof(std::max_align_t)}); }
        PoolAllocator(const PoolAllocator&) = delete;
        PoolAllocator& operator=(const PoolAllocator&) = delete;

        void* Allocate()
        {
            if (!m_free) throw std::bad_alloc();
            FreeNode* node = m_free;
            m_free = node->next;
            const auto index = static_cast<std::size_t>(reinterpret_cast<std::byte*>(node) - m_memory) / m_blockSize;
            m_allocated[index] = true;
            ++m_inUse;
            return node;
        }

        void Deallocate(void* memory) noexcept
        {
            if (!memory || !Owns(memory)) return;
            const auto offset = static_cast<std::size_t>(reinterpret_cast<std::uintptr_t>(memory) - reinterpret_cast<std::uintptr_t>(m_memory));
            if (offset % m_blockSize != 0) return;
            const auto index = offset / m_blockSize;
            if (index >= m_allocated.size() || !m_allocated[index]) return;
            m_allocated[index] = false;
            auto* node = static_cast<FreeNode*>(memory);
            node->next = m_free;
            m_free = node;
            --m_inUse;
        }

        [[nodiscard]] bool Owns(const void* memory) const noexcept
        {
            const auto value = reinterpret_cast<std::uintptr_t>(memory);
            const auto begin = reinterpret_cast<std::uintptr_t>(m_memory);
            return value >= begin && value < begin + m_blockSize * m_blockCount;
        }
        [[nodiscard]] std::size_t InUse() const noexcept { return m_inUse; }
        [[nodiscard]] std::size_t Capacity() const noexcept { return m_blockCount; }

    private:
        static std::size_t Align(std::size_t value) noexcept
        {
            constexpr auto alignment = alignof(std::max_align_t);
            return (value + alignment - 1) & ~(alignment - 1);
        }
        std::size_t m_blockSize = 0;
        std::size_t m_blockCount = 0;
        std::size_t m_inUse = 0;
        std::vector<bool> m_allocated;
        std::byte* m_memory = nullptr;
        FreeNode* m_free = nullptr;
    };
}
