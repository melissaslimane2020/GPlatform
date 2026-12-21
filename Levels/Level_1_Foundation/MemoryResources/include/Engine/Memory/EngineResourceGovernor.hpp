#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace Engine {

class EngineResourceGovernor final {
    struct State final {
        struct CategorySnapshot {
            std::size_t limit{};
            std::size_t reserved{};
            std::size_t used{};
            std::size_t peak{};
            std::uint64_t reservations{}; // cumulative successful reservations
            std::uint64_t active_reservations{};
            std::uint64_t rejections{};
        };

        struct Snapshot {
            std::size_t global_limit{};
            std::size_t global_used{};
            std::size_t global_peak{};
            std::uint64_t total_reservations{}; // cumulative successful reservations
            std::uint64_t active_reservations{};
            std::uint64_t total_rejections{};
            std::map<std::string, CategorySnapshot, std::less<>> categories;
        };

        explicit State(std::size_t limit) noexcept : global_limit(limit) {}

        mutable std::mutex mutex;
        std::size_t global_limit{};
        std::size_t global_used{};
        std::size_t global_peak{};
        std::uint64_t total_reservations{};
        std::uint64_t active_reservations{};
        std::uint64_t total_rejections{};
        std::map<std::string, CategorySnapshot, std::less<>> categories;
    };

public:
    using CategorySnapshot = State::CategorySnapshot;
    using Snapshot = State::Snapshot;

    class Reservation final {
        friend class EngineResourceGovernor;
        std::shared_ptr<State> state_;
        std::string category_;
        std::size_t bytes_{};

        Reservation(std::shared_ptr<State> state, std::string category,
                    std::size_t bytes) noexcept
            : state_(std::move(state)), category_(std::move(category)), bytes_(bytes) {}

    public:
        Reservation() = default;
        ~Reservation() { reset(); }
        Reservation(const Reservation&) = delete;
        Reservation& operator=(const Reservation&) = delete;

        Reservation(Reservation&& other) noexcept
            : state_(std::move(other.state_)),
              category_(std::move(other.category_)),
              bytes_(std::exchange(other.bytes_, 0)) {}

        Reservation& operator=(Reservation&& other) noexcept {
            if (this != &other) {
                reset();
                state_ = std::move(other.state_);
                category_ = std::move(other.category_);
                bytes_ = std::exchange(other.bytes_, 0);
            }
            return *this;
        }

        explicit operator bool() const noexcept { return static_cast<bool>(state_); }
        std::size_t bytes() const noexcept { return bytes_; }
        std::string_view category() const noexcept { return category_; }

        void reset() noexcept {
            if (state_) {
                EngineResourceGovernor::release(state_, category_, bytes_);
                state_.reset();
            }
            bytes_ = 0;
            category_.clear();
        }
    };

    explicit EngineResourceGovernor(std::size_t global_limit)
        : state_(std::make_shared<State>(global_limit)) {}

    EngineResourceGovernor(const EngineResourceGovernor&) = delete;
    EngineResourceGovernor& operator=(const EngineResourceGovernor&) = delete;

    bool set_global_limit(std::size_t limit) noexcept {
        std::lock_guard lock(state_->mutex);
        if (limit < state_->global_used) return false;
        const auto available_after_limit = limit - state_->global_used;
        std::size_t protected_total = 0;
        for (const auto& [name, category] : state_->categories) {
            (void)name;
            const auto unconsumed = category.reserved > category.used
                ? category.reserved - category.used : 0;
            if (unconsumed > available_after_limit - protected_total) return false;
            protected_total += unconsumed;
        }
        state_->global_limit = limit;
        return true;
    }

    bool set_category_limit(std::string category, std::size_t limit) {
        if (category.empty()) return false;
        std::lock_guard lock(state_->mutex);
        auto it = state_->categories.find(category);
        if (it != state_->categories.end() &&
            (limit < it->second.used || limit < it->second.reserved)) return false;
        if (it == state_->categories.end()) {
            state_->categories.emplace(std::move(category), CategorySnapshot{limit});
        } else {
            it->second.limit = limit;
        }
        return true;
    }

    // Protect a minimum global-budget share for one category.
    bool set_category_reserved_quota(std::string category, std::size_t bytes) {
        if (category.empty()) return false;
        std::lock_guard lock(state_->mutex);
        auto it = state_->categories.find(category);
        if (it == state_->categories.end() || bytes > it->second.limit) return false;
        const auto available = state_->global_limit - state_->global_used;
        std::size_t protected_total = 0;
        for (const auto& [name, current] : state_->categories) {
            const auto requested = name == category ? bytes : current.reserved;
            const auto unconsumed = requested > current.used ? requested - current.used : 0;
            if (unconsumed > available - protected_total) return false;
            protected_total += unconsumed;
        }
        it->second.reserved = bytes;
        return true;
    }

    Reservation try_reserve(std::string_view category, std::size_t bytes) {
        if (category.empty() || bytes == 0) {
            reject(state_, category);
            return {};
        }

        std::string owned_category(category);
        std::lock_guard lock(state_->mutex);
        auto it = state_->categories.find(owned_category);
        std::size_t protected_for_others = 0;
        if (it != state_->categories.end()) {
            for (const auto& [name, current] : state_->categories) {
                if (name == owned_category || current.reserved <= current.used) continue;
                const auto unconsumed = current.reserved - current.used;
                if (unconsumed > state_->global_limit - protected_for_others) {
                    protected_for_others = state_->global_limit;
                    break;
                }
                protected_for_others += unconsumed;
            }
        }
        const auto global_available = state_->global_limit - state_->global_used;
        if (it == state_->categories.end() ||
            bytes > global_available ||
            protected_for_others > global_available ||
            bytes > global_available - protected_for_others ||
            bytes > it->second.limit - it->second.used) {
            increment_saturated(state_->total_rejections);
            if (it != state_->categories.end()) increment_saturated(it->second.rejections);
            return {};
        }

        it->second.used += bytes;
        if (it->second.used > it->second.peak) it->second.peak = it->second.used;
        increment_saturated(it->second.reservations);
        increment_saturated(it->second.active_reservations);
        state_->global_used += bytes;
        if (state_->global_used > state_->global_peak) state_->global_peak = state_->global_used;
        increment_saturated(state_->total_reservations);
        increment_saturated(state_->active_reservations);
        return Reservation(state_, std::move(owned_category), bytes);
    }

    Snapshot snapshot() const {
        std::lock_guard lock(state_->mutex);
        return {state_->global_limit, state_->global_used, state_->global_peak,
                state_->total_reservations, state_->active_reservations,
                state_->total_rejections, state_->categories};
    }

private:
    std::shared_ptr<State> state_;

    static void increment_saturated(std::uint64_t& value) noexcept {
        if (value != std::numeric_limits<std::uint64_t>::max()) ++value;
    }

    static void reject(const std::shared_ptr<State>& state,
                       std::string_view category) noexcept {
        std::lock_guard lock(state->mutex);
        increment_saturated(state->total_rejections);
        auto it = state->categories.find(category);
        if (it != state->categories.end()) increment_saturated(it->second.rejections);
    }

    static void release(const std::shared_ptr<State>& state,
                        std::string_view category, std::size_t bytes) noexcept {
        std::lock_guard lock(state->mutex);
        auto it = state->categories.find(category);
        if (it == state->categories.end() || bytes > it->second.used ||
            bytes > state->global_used) return;
        it->second.used -= bytes;
        state->global_used -= bytes;
        if (it->second.active_reservations != 0) --it->second.active_reservations;
        if (state->active_reservations != 0) --state->active_reservations;
    }
};

} // namespace Engine
