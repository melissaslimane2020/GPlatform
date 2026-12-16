#pragma once
#include <cstddef>
#include <memory>
#include <mutex>
namespace Engine {
class LinearArena {
 std::unique_ptr<std::byte[]> storage_;std::size_t capacity_{},offset_{};mutable std::mutex mutex_;
public:explicit LinearArena(std::size_t bytes);LinearArena(const LinearArena&)=delete;LinearArena& operator=(const LinearArena&)=delete;
 void* allocate(std::size_t bytes,std::size_t alignment=alignof(std::max_align_t));template<class T,class... A>T* create(A&&... a){void* p=allocate(sizeof(T),alignof(T));return p?::new(p)T(static_cast<A&&>(a)...):nullptr;}
 void reset()noexcept;std::size_t capacity()const noexcept{return capacity_;}std::size_t used()const noexcept;std::size_t remaining()const noexcept;
};}
