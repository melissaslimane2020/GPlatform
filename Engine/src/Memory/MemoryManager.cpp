#include "Engine/Memory/MemoryManager.hpp"
#include <exception>
namespace Engine {
Result<void> MemoryManager::create_pool(std::string name,std::size_t block,std::size_t count){if(name.empty())return Result<void>::failure(ErrorCode::InvalidArgument,"Pool name is required");std::unique_ptr<PoolAllocator> p;try{p=std::make_unique<PoolAllocator>(block,count);}catch(const std::exception& e){return Result<void>::failure(ErrorCode::Internal,e.what(),name);}std::lock_guard l(mutex_);if(pools_.contains(name))return Result<void>::failure(ErrorCode::AlreadyExists,"Pool already exists",name);pools_.emplace(std::move(name),std::move(p));return Result<void>::success();}
PoolAllocator* MemoryManager::pool(std::string_view name)noexcept{std::lock_guard l(mutex_);auto i=pools_.find(name);return i==pools_.end()?nullptr:i->second.get();}
void* MemoryManager::allocate_from_pool(std::string_view name,std::size_t n,std::size_t a)noexcept{auto* p=pool(name);return p?p->allocate(n,a):nullptr;}
void MemoryManager::deallocate_to_pool(std::string_view name,void* p)noexcept{if(auto* a=pool(name))a->deallocate(p);}
}
