#pragma once
#include "Engine/Memory/Allocator.hpp"
#include <cstddef>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

namespace Engine {

// Thread-safe admission controller. Limits are hard accounting limits for reservations
// made through this object; they do not account for allocations made outside it.
class ResourceGovernor {
public:
    struct Snapshot {
        std::size_t limit{};
        std::size_t used{};
        std::size_t peak{};
        std::size_t reservations{};
        std::size_t rejected{};
    };

    class Reservation {
        friend class ResourceGovernor;
        ResourceGovernor* owner_{};
        std::string category_;
        std::size_t bytes_{};
        Reservation(ResourceGovernor* owner, std::string category, std::size_t bytes)
            : owner_(owner), category_(std::move(category)), bytes_(bytes) {}
    public:
        Reservation() = default;
        ~Reservation() { reset(); }
        Reservation(const Reservation&) = delete;
        Reservation& operator=(const Reservation&) = delete;
        Reservation(Reservation&& other) noexcept
            : owner_(std::exchange(other.owner_, nullptr)),
              category_(std::move(other.category_)),
              bytes_(std::exchange(other.bytes_, 0)) {}
        Reservation& operator=(Reservation&& other) noexcept {
            if (this != &other) {
                reset();
                owner_ = std::exchange(other.owner_, nullptr);
                category_ = std::move(other.category_);
                bytes_ = std::exchange(other.bytes_, 0);
            }
            return *this;
        }
        void reset() noexcept {
            if (owner_) owner_->release(category_, bytes_);
            owner_ = nullptr;
            bytes_ = 0;
            category_.clear();
        }
        std::size_t bytes() const noexcept { return bytes_; }
        explicit operator bool() const noexcept { return owner_ != nullptr; }
    };

    explicit ResourceGovernor(std::size_t global_limit = std::numeric_limits<std::size_t>::max())
        : global_limit_(global_limit) {}

    bool set_global_limit(std::size_t limit) noexcept {
        std::lock_guard lock(mutex_);
        if (limit < global_used_) return false;
        global_limit_ = limit;
        return true;
    }

    bool set_category_limit(const std::string& category, std::size_t limit) {
        if (category.empty()) return false;
        std::lock_guard lock(mutex_);
        auto& state = categories_[category];
        if (limit < state.used) return false;
        state.limit = limit;
        return true;
    }

    std::optional<Reservation> try_reserve(const std::string& category, std::size_t bytes) {
        if (category.empty() || bytes == 0) return std::nullopt;
        std::lock_guard lock(mutex_);
        auto it = categories_.find(category);
        if (it == categories_.end()) {
            ++rejected_;
            return std::nullopt; // categories must be explicitly provisioned
        }
        auto& state = it->second;
        if (bytes > global_limit_ - global_used_ || bytes > state.limit - state.used) {
            ++rejected_;
            ++state.rejected;
            return std::nullopt;
        }
        global_used_ += bytes;
        state.used += bytes;
        global_peak_ = global_peak_ < global_used_ ? global_used_ : global_peak_;
        state.peak = state.peak < state.used ? state.used : state.peak;
        ++state.reservations;
        ++global_reservations_;
        return Reservation(this, category, bytes);
    }

    Snapshot global_snapshot() const noexcept {
        std::lock_guard lock(mutex_);
        return {global_limit_, global_used_, global_peak_, global_reservations_, rejected_};
    }

    std::optional<Snapshot> category_snapshot(const std::string& category) const noexcept {
        std::lock_guard lock(mutex_);
        auto it = categories_.find(category);
        if (it == categories_.end()) return std::nullopt;
        const auto& s = it->second;
        return Snapshot{s.limit, s.used, s.peak, s.reservations, s.rejected};
    }

private:
    struct CategoryState {
        std::size_t limit{std::numeric_limits<std::size_t>::max()};
        std::size_t used{}, peak{}, reservations{}, rejected{};
    };
    mutable std::mutex mutex_;
    std::unordered_map<std::string, CategoryState> categories_;
    std::size_t global_limit_, global_used_{}, global_peak_{}, global_reservations_{}, rejected_{};

    void release(const std::string& category, std::size_t bytes) noexcept {
        std::lock_guard lock(mutex_);
        auto it = categories_.find(category);
        if (it == categories_.end() || bytes > it->second.used || bytes > global_used_) return;
        it->second.used -= bytes;
        global_used_ -= bytes;
    }
};

// Allocator adapter that makes governor quotas apply to actual allocations.
// The governor must outlive this adapter and all reservations issued by it.
class GovernedAllocator final : public IAllocator {
    struct Record {
        std::size_t bytes{}, alignment{};
        ResourceGovernor::Reservation reservation;
    };
    IAllocator& upstream_;
    ResourceGovernor& governor_;
    std::string category_;
    mutable std::mutex mutex_;
    std::unordered_map<void*, Record> live_;
public:
    GovernedAllocator(IAllocator& upstream, ResourceGovernor& governor, std::string category)
        : upstream_(upstream), governor_(governor), category_(std::move(category)) {}
    ~GovernedAllocator() override {
        std::lock_guard lock(mutex_);
        for (auto& entry : live_)
            upstream_.deallocate(entry.first, entry.second.bytes, entry.second.alignment);
        live_.clear();
    }
    GovernedAllocator(const GovernedAllocator&) = delete;
    GovernedAllocator& operator=(const GovernedAllocator&) = delete;

    void* allocate(std::size_t bytes, std::size_t alignment = alignof(std::max_align_t)) override {
        if (!bytes) return nullptr;
        auto reservation = governor_.try_reserve(category_, bytes);
        if (!reservation) return nullptr;
        void* memory = upstream_.allocate(bytes, alignment);
        if (!memory) return nullptr; // reservation rolls back
        try {
            std::lock_guard lock(mutex_);
            auto [it, inserted] = live_.emplace(memory, Record{bytes, alignment, std::move(*reservation)});
            if (!inserted) {
                upstream_.deallocate(memory, bytes, alignment);
                return nullptr;
            }
        } catch (...) {
            upstream_.deallocate(memory, bytes, alignment);
            return nullptr;
        }
        return memory;
    }

    void deallocate(void* memory, std::size_t = 0,
                    std::size_t = alignof(std::max_align_t)) noexcept override {
        if (!memory) return;
        Record record;
        {
            std::lock_guard lock(mutex_);
            auto it = live_.find(memory);
            if (it == live_.end()) return; // unknown and duplicate frees never release quota
            record = std::move(it->second);
            live_.erase(it);
        }
        upstream_.deallocate(memory, record.bytes, record.alignment);
        record.reservation.reset();
    }

    std::size_t live_allocations() const noexcept {
        std::lock_guard lock(mutex_);
        return live_.size();
    }
};
} // namespace Engine
