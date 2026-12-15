#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <future>
#include <functional>
#include <mutex>
#include <memory>
#include <stdexcept>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "GPlatform/Core/EventFilter.hpp"
#include "GPlatform/Core/JobSystem.hpp"

namespace GPlatform::Core
{
    // Priority is applied to the queued dispatch job, not merely stored as metadata.
    // Lower numeric values are scheduled first by JobSystem.
    enum class EventPriority : std::uint8_t
    {
        Critical = 0,
        High = 1,
        Normal = 2,
        Low = 3,
        Background = 4
    };

    // Synchronous, typed event delivery. Unsubscribe is safe during dispatch.
    class EventBus final
    {
        struct Slot
        {
            std::uint64_t id = 0;
            std::atomic_bool active{true};
            std::function<void(const void*)> callback;
        };

    public:
        EventBus() : m_filter(std::make_shared<EventFilter>()) {}
        EventBus(const EventBus&) = delete;
        EventBus& operator=(const EventBus&) = delete;

        // Configure type-level and predicate-based filtering used by both dispatch paths.
        [[nodiscard]] EventFilter& Filters() noexcept { return *m_filter; }
        [[nodiscard]] const EventFilter& Filters() const noexcept { return *m_filter; }

        template<class Event, class Function>
        std::uint64_t Subscribe(Function&& function)
        {
            std::scoped_lock lock(m_mutex);
            const auto id = ++m_nextId;
            auto slot = std::make_shared<Slot>();
            slot->id = id;
            slot->callback = [fn = std::forward<Function>(function)](const void* event) mutable
            {
                fn(*static_cast<const Event*>(event));
            };
            m_slots[typeid(Event)].push_back(std::move(slot));
            return id;
        }

        template<class Event>
        void Publish(const Event& event) const
        {
            if (!m_filter->Allows(event)) return;
            std::vector<std::shared_ptr<Slot>> snapshot;
            {
                std::scoped_lock lock(m_mutex);
                const auto found = m_slots.find(typeid(Event));
                if (found == m_slots.end()) return;
                snapshot = found->second;
            }
            for (const auto& slot : snapshot)
            {
                const bool active = slot->active.load(std::memory_order_acquire);
                if (active)
                {
                    // Observer failures are isolated so remaining listeners still run.
                    try { slot->callback(&event); }
                    catch (...) {}
                }
            }
        }

        // Backwards-compatible overload: asynchronous events default to Normal priority.
        template<class Event>
        [[nodiscard]] std::future<void> PublishAsync(JobSystem& jobs, Event event) const
        {
            return PublishAsync(jobs, std::move(event), EventPriority::Normal);
        }

        // Enqueue the event delivery at the corresponding JobSystem priority.
        // The queued job owns both the event value and its listener snapshot.
        template<class Event>
        [[nodiscard]] std::future<void> PublishAsync(
            JobSystem& jobs, Event event, const EventPriority priority) const
        {
            const auto priorityIndex = static_cast<std::uint8_t>(priority);
            if (priorityIndex > static_cast<std::uint8_t>(EventPriority::Background))
                throw std::invalid_argument("Invalid event priority");

            std::vector<std::shared_ptr<Slot>> snapshot;
            {
                std::scoped_lock lock(m_mutex);
                const auto found = m_slots.find(typeid(Event));
                if (found != m_slots.end()) snapshot = found->second;
            }

            // Keep the filter alive until the queued job evaluates the current policy.
            const auto filter = m_filter;
            return jobs.Submit(static_cast<JobPriority>(priority),
                [snapshot = std::move(snapshot), event = std::move(event), filter]() mutable
                {
                    if (!filter->Allows(event)) return;
                    for (const auto& slot : snapshot)
                    {
                        if (!slot->active.load(std::memory_order_acquire)) continue;
                        try { slot->callback(&event); }
                        catch (...) { /* Isolate observer failures and continue dispatch. */ }
                    }
                });
        }

        template<class Event>
        bool Unsubscribe(const std::uint64_t id) noexcept
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_slots.find(typeid(Event));
            if (found == m_slots.end()) return false;
            for (const auto& slot : found->second)
            {
                if (slot->id == id && slot->active.exchange(false, std::memory_order_acq_rel))
                {
                    return true;
                }
            }
            return false;
        }

        void Clear() noexcept
        {
            std::scoped_lock lock(m_mutex);
            for (auto& entry : m_slots)
                for (auto& slot : entry.second) slot->active.store(false, std::memory_order_release);
            m_slots.clear();
        }

    private:
        mutable std::mutex m_mutex;
        mutable std::unordered_map<std::type_index, std::vector<std::shared_ptr<Slot>>> m_slots;
        std::shared_ptr<EventFilter> m_filter;
        std::uint64_t m_nextId = 0;
    };
}
