#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <utility>

namespace GPlatform::Events {

// Reset prevents new callback admissions. A callback admitted before Reset may
// finish afterwards; Reset deliberately never waits for user code to return.
class EventSubscription final {
public:
    EventSubscription() = default;

    EventSubscription(
        std::shared_ptr<std::atomic_bool> active,
        std::shared_ptr<std::recursive_mutex> admissionGate)
        : active_(std::move(active)),
          admissionGate_(std::move(admissionGate)) {}

    EventSubscription(const EventSubscription&) = delete;
    EventSubscription& operator=(const EventSubscription&) = delete;

    EventSubscription(EventSubscription&&) noexcept = default;

    EventSubscription& operator=(EventSubscription&& other) noexcept {
        if (this != &other) {
            Reset();
            active_ = std::move(other.active_);
            admissionGate_ = std::move(other.admissionGate_);
        }
        return *this;
    }

    ~EventSubscription() {
        Reset();
    }

    void Reset() noexcept {
        if (active_) {
            if (admissionGate_) {
                std::scoped_lock lock(*admissionGate_);
                active_->store(false, std::memory_order_release);
            } else {
                active_->store(false, std::memory_order_release);
            }
        }
        active_.reset();
        admissionGate_.reset();
    }

    [[nodiscard]] bool IsActive() const noexcept {
        return active_ && active_->load(std::memory_order_acquire);
    }

private:
    std::shared_ptr<std::atomic_bool> active_;
    std::shared_ptr<std::recursive_mutex> admissionGate_;
};

} // namespace GPlatform::Events
