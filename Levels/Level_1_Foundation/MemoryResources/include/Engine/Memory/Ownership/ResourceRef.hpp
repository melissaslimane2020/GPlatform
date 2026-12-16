#pragma once

#include "Engine/Memory/Ownership/ResourceHandle.hpp"

#include <memory>
#include <utility>

namespace Engine {

// Strong, typed lifetime pin for a resource. The handle identifies the registry
// entry; the shared pointer keeps the object alive even after registry removal.
template<class T>
class ResourceRef final {
    ResourceHandle<T> handle_{};
    std::shared_ptr<T> object_;

public:
    ResourceRef() = default;
    ResourceRef(ResourceHandle<T> handle, std::shared_ptr<T> object) noexcept
        : handle_(handle), object_(std::move(object)) {}

    explicit operator bool() const noexcept { return static_cast<bool>(object_); }
    T* get() const noexcept { return object_.get(); }
    T& operator*() const { return *object_; }
    T* operator->() const noexcept { return object_.get(); }
    ResourceHandle<T> handle() const noexcept { return handle_; }
    const std::shared_ptr<T>& shared() const noexcept { return object_; }
    void reset() noexcept { object_.reset(); handle_ = {}; }
};

// Non-owning reference to the lifetime control block. lock() succeeds while
// at least one strong reference still owns the resource object.
template<class T>
class WeakResourceRef final {
    ResourceHandle<T> handle_{};
    std::weak_ptr<T> object_;

public:
    WeakResourceRef() = default;
    WeakResourceRef(ResourceHandle<T> handle, const std::shared_ptr<T>& object) noexcept
        : handle_(handle), object_(object) {}

    bool expired() const noexcept { return object_.expired(); }
    ResourceHandle<T> handle() const noexcept { return handle_; }
    ResourceRef<T> lock() const noexcept { return ResourceRef<T>(handle_, object_.lock()); }
};

// Explicit RAII lease. Its lifetime pins the object and can be moved between
// systems without exposing registry internals.
template<class T>
class ResourceLease final {
    ResourceRef<T> resource_;

public:
    ResourceLease() = default;
    explicit ResourceLease(ResourceRef<T> resource) noexcept
        : resource_(std::move(resource)) {}

    explicit operator bool() const noexcept { return static_cast<bool>(resource_); }
    T* get() const noexcept { return resource_.get(); }
    T& operator*() const { return *resource_; }
    T* operator->() const noexcept { return resource_.get(); }
    ResourceHandle<T> handle() const noexcept { return resource_.handle(); }
    void reset() noexcept { resource_.reset(); }
};

} // namespace Engine
