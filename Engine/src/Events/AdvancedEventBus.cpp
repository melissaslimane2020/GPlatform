#include "Engine/Events/AdvancedEventBus.hpp"
#include <algorithm>
#include <exception>
#include <string>

namespace Engine {

std::size_t AdvancedEventBus::priority_index(EventPriority priority) noexcept {
    switch (priority) {
        case EventPriority::Critical: return 0;
        case EventPriority::Normal: return 1;
        case EventPriority::Background: return 2;
    }
    return 1;
}

AdvancedEventBus::AdvancedEventBus(std::size_t capacity, BackpressurePolicy policy)
    : capacity_(capacity ? capacity : 1), policy_(policy) {}

AdvancedEventBus::~AdvancedEventBus() { stop(); }

bool AdvancedEventBus::start(std::size_t count) {
    if (count == 0) count = 1;
    std::unique_lock lock(mutex_);
    if (started_) return false;
    stopping_ = false;
    try {
        for (std::size_t i = 0; i < count; ++i)
            workers_.emplace_back([this] { worker(); });
    } catch (...) {
        stopping_ = true;
        lock.unlock();
        readable_.notify_all();
        for (auto& thread : workers_)
            if (thread.joinable()) thread.join();
        workers_.clear();
        return false;
    }
    started_ = true;
    return true;
}

bool AdvancedEventBus::pop_oldest_locked() {
    // Drop the lowest-priority queued delivery first. A dropped delivery is
    // retained in the dead-letter stream instead of disappearing silently.
    for (int index = 2; index >= 0; --index) {
        auto& queue = queues_[static_cast<std::size_t>(index)];
        if (queue.empty()) continue;
        Job dropped = std::move(queue.front());
        queue.pop_front();
        --queued_;
        dropped_.fetch_add(1, std::memory_order_relaxed);
        record_dead_letter_locked(dropped, "delivery evicted by DropOldest backpressure");
        writable_.notify_all();
        return true;
    }
    return false;
}

void AdvancedEventBus::record_dead_letter_locked(const Job& job, const std::string& error) {
    constexpr std::size_t maximum_dead_letters = 256;
    if (dead_letters_.size() == maximum_dead_letters)
        dead_letters_.erase(dead_letters_.begin());
    dead_letters_.push_back({job.sequence, job.subscription_id, job.event_type,
                             job.attempt + 1, error});
    dead_lettered_.fetch_add(1, std::memory_order_relaxed);
}

void AdvancedEventBus::worker() {
    for (;;) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            readable_.wait(lock, [this] { return stopping_ || queued_ > 0; });
            if (stopping_ && queued_ == 0) return;
            std::size_t index = 0;
            while (index < queues_.size() && queues_[index].empty()) ++index;
            if (index == queues_.size()) continue;
            job = std::move(queues_[index].front());
            queues_[index].pop_front();
            --queued_;
            ++active_;
            writable_.notify_all();
        }

        bool failed = false;
        std::string error;
        try {
            job.callback();
        } catch (const std::exception& exception) {
            failed = true;
            error = exception.what();
            if (error.empty()) error = "std::exception with empty what()";
        } catch (...) {
            failed = true;
            error = "non-standard exception";
        }

        {
            std::lock_guard lock(mutex_);
            --active_;
            if (!failed) {
                delivered_.fetch_add(1, std::memory_order_relaxed);
            } else {
                failed_attempts_.fetch_add(1, std::memory_order_relaxed);
                if (job.attempt < job.max_retries && !stopping_) {
                    ++job.attempt;
                    queues_[priority_index(job.priority)].push_back(std::move(job));
                    ++queued_;
                    retried_.fetch_add(1, std::memory_order_relaxed);
                } else {
                    record_dead_letter_locked(job, error);
                }
            }
        }
        readable_.notify_all();
        writable_.notify_all();
    }
}

void AdvancedEventBus::stop() {
    {
        std::lock_guard lock(mutex_);
        if (!started_) return;
        stopping_ = true;
    }
    readable_.notify_all();
    writable_.notify_all();
    for (auto& thread : workers_)
        if (thread.joinable()) thread.join();
    std::lock_guard lock(mutex_);
    workers_.clear();
    started_ = false;
}

AdvancedEventBusStats AdvancedEventBus::stats() const {
    std::lock_guard lock(mutex_);
    std::size_t subscriber_count = 0;
    for (const auto& [_, items] : subscribers_) subscriber_count += items.size();
    return {accepted_.load(std::memory_order_relaxed),
            delivered_.load(std::memory_order_relaxed),
            failed_attempts_.load(std::memory_order_relaxed),
            retried_.load(std::memory_order_relaxed),
            dead_lettered_.load(std::memory_order_relaxed),
            dropped_.load(std::memory_order_relaxed),
            queued_, active_, subscriber_count};
}

std::vector<DeadLetterEvent> AdvancedEventBus::dead_letters() const {
    std::lock_guard lock(mutex_);
    return dead_letters_;
}

} // namespace Engine
