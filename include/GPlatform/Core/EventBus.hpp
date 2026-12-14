#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <mutex>
#include <memory>
#include <typeindex>
#include <unordered_map>
#include <vector>
#include <utility>

namespace GPlatform::Core
{
    // Synchronous, typed event delivery. Unsubscribe is safe during dispatch.
    class EventBus final
    {
        struct Slot
        {
            std::uint64_t id = 0;
            bool active = true;
            std::function<void(const void*)> callback;
        };

    public:
        EventBus() = default;
        EventBus(const EventBus&) = delete;
        EventBus& operator=(const EventBus&) = delete;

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
            std::vector<std::shared_ptr<Slot>> snapshot;
            {
                std::scoped_lock lock(m_mutex);
                const auto found = m_slots.find(typeid(Event));
                if (found == m_slots.end()) return;
                snapshot = found->second;
            }
            for (const auto& slot : snapshot)
            {
                bool active = false;
                {
                    std::scoped_lock lock(m_mutex);
                    active = slot->active;
                }
                if (active)
                {
                    // Observer failures are isolated so remaining listeners still run.
                    try { slot->callback(&event); }
                    catch (...) {}
                }
            }
        }

        template<class Event>
        bool Unsubscribe(const std::uint64_t id) noexcept
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_slots.find(typeid(Event));
            if (found == m_slots.end()) return false;
            for (const auto& slot : found->second)
            {
                if (slot->id == id && slot->active)
                {
                    slot->active = false;
                    return true;
                }
            }
            return false;
        }

        void Clear() noexcept
        {
            std::scoped_lock lock(m_mutex);
            for (auto& entry : m_slots)
                for (auto& slot : entry.second) slot->active = false;
            m_slots.clear();
        }

    private:
        mutable std::mutex m_mutex;
        mutable std::unordered_map<std::type_index, std::vector<std::shared_ptr<Slot>>> m_slots;
        std::uint64_t m_nextId = 0;
    };
}
