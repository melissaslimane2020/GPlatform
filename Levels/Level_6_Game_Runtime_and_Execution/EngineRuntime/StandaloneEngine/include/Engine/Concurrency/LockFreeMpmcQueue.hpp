#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>
namespace Engine {
// Bounded Vyukov-style MPMC ring. Calls never wait; false means full/empty.
// Atomic progress is lock-free only when size_t atomics are lock-free on this target.
template<class T> class LockFreeMpmcQueue {
    static_assert(std::is_nothrow_move_constructible_v<T>);
    static_assert(std::is_nothrow_move_assignable_v<T>);
    static_assert(std::is_nothrow_destructible_v<T>);
    struct alignas(64) Cell {
        std::atomic<std::size_t> sequence{0};
        alignas(T) std::byte storage[sizeof(T)];
        T* value() noexcept { return std::launder(reinterpret_cast<T*>(storage)); }
    };
public:
    explicit LockFreeMpmcQueue(std::size_t capacity)
        : capacity_(capacity), mask_(capacity - 1), cells_(capacity ? new Cell[capacity] : nullptr) {
        if (capacity < 2 || (capacity & (capacity - 1)) != 0)
            throw std::invalid_argument("capacity must be a power of two >= 2");
        for (std::size_t i=0;i<capacity_;++i) cells_[i].sequence.store(i,std::memory_order_relaxed);
    }
    LockFreeMpmcQueue(const LockFreeMpmcQueue&)=delete;
    LockFreeMpmcQueue& operator=(const LockFreeMpmcQueue&)=delete;
    ~LockFreeMpmcQueue() noexcept { T* item=nullptr; while(try_discard(item)) {} }
    bool try_enqueue(T value) noexcept {
        Cell* cell=nullptr; std::size_t pos=enqueue_pos_.load(std::memory_order_relaxed);
        for (;;) {
            cell=&cells_[pos&mask_];
            const std::size_t seq=cell->sequence.load(std::memory_order_acquire);
            const std::size_t diff=seq-pos;
            if(diff==0) { if(enqueue_pos_.compare_exchange_weak(pos,pos+1,std::memory_order_relaxed,std::memory_order_relaxed)) break; }
            else if(diff>std::numeric_limits<std::size_t>::max()/2) return false;
            else pos=enqueue_pos_.load(std::memory_order_relaxed);
        }
        ::new(static_cast<void*>(cell->storage)) T(std::move(value));
        cell->sequence.store(pos+1,std::memory_order_release);
        return true;
    }
    bool try_dequeue(T& output) noexcept {
        Cell* cell=nullptr; std::size_t pos=dequeue_pos_.load(std::memory_order_relaxed);
        for (;;) {
            cell=&cells_[pos&mask_]; const std::size_t seq=cell->sequence.load(std::memory_order_acquire);
            const std::size_t diff=seq-(pos+1);
            if(diff==0) { if(dequeue_pos_.compare_exchange_weak(pos,pos+1,std::memory_order_relaxed,std::memory_order_relaxed)) break; }
            else if(diff>std::numeric_limits<std::size_t>::max()/2) return false;
            else pos=dequeue_pos_.load(std::memory_order_relaxed);
        }
        T* item=cell->value(); output=std::move(*item); item->~T();
        cell->sequence.store(pos+capacity_,std::memory_order_release); return true;
    }
    std::size_t capacity() const noexcept { return capacity_; }
    bool is_lock_free() const noexcept {
        return enqueue_pos_.is_lock_free() && dequeue_pos_.is_lock_free() && cells_[0].sequence.is_lock_free();
    }
private:
    bool try_discard(T*& output) noexcept {
        Cell* cell=nullptr; std::size_t pos=dequeue_pos_.load(std::memory_order_relaxed);
        for (;;) {
            cell=&cells_[pos&mask_]; const std::size_t seq=cell->sequence.load(std::memory_order_acquire);
            const std::size_t diff=seq-(pos+1);
            if(diff==0) { if(dequeue_pos_.compare_exchange_weak(pos,pos+1,std::memory_order_relaxed,std::memory_order_relaxed)) break; }
            else if(diff>std::numeric_limits<std::size_t>::max()/2) return false;
            else pos=dequeue_pos_.load(std::memory_order_relaxed);
        }
        output=cell->value(); output->~T(); cell->sequence.store(pos+capacity_,std::memory_order_release); return true;
    }
    const std::size_t capacity_,mask_;
    std::unique_ptr<Cell[]> cells_;
    alignas(64) std::atomic<std::size_t> enqueue_pos_{0};
    alignas(64) std::atomic<std::size_t> dequeue_pos_{0};
};
} // namespace Engine
