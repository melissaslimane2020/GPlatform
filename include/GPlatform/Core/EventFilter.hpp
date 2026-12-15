#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    // Thread-safe, fail-closed event filtering. A disabled event type is rejected;
    // otherwise every registered predicate for that type must accept the event.
    class EventFilter final
    {
        struct Rule
        {
            std::string name;
            std::function<bool(const void*)> predicate;
        };

        struct TypePolicy
        {
            bool enabled = true;
            std::vector<Rule> rules;
        };

    public:
        EventFilter() = default;
        EventFilter(const EventFilter&) = delete;
        EventFilter& operator=(const EventFilter&) = delete;

        void SetEnabled(bool enabled) noexcept
        {
            std::scoped_lock lock(m_mutex);
            m_enabled = enabled;
        }

        [[nodiscard]] bool IsEnabled() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_enabled;
        }

        template<class Event>
        void SetTypeEnabled(bool enabled)
        {
            std::scoped_lock lock(m_mutex);
            m_typePolicies[typeid(Event)].enabled = enabled;
        }

        template<class Event, class Predicate>
        bool AddRule(std::string name, Predicate&& predicate)
        {
            if (name.empty()) return false;
            std::scoped_lock lock(m_mutex);
            auto& rules = m_typePolicies[typeid(Event)].rules;
            if (std::any_of(rules.begin(), rules.end(),
                [&](const Rule& rule) { return rule.name == name; }))
                return false;

            rules.push_back(Rule{
                std::move(name),
                [fn = std::forward<Predicate>(predicate)](const void* event) mutable
                {
                    return static_cast<bool>(fn(*static_cast<const Event*>(event)));
                }});
            return true;
        }

        template<class Event>
        bool RemoveRule(const std::string& name)
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_typePolicies.find(typeid(Event));
            if (found == m_typePolicies.end()) return false;
            auto& rules = found->second.rules;
            const auto rule = std::find_if(rules.begin(), rules.end(),
                [&](const Rule& candidate) { return candidate.name == name; });
            if (rule == rules.end()) return false;
            rules.erase(rule);
            return true;
        }

        template<class Event>
        void ClearRules()
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_typePolicies.find(typeid(Event));
            if (found != m_typePolicies.end()) found->second.rules.clear();
        }

        template<class Event>
        [[nodiscard]] bool Allows(const Event& event) const noexcept
        {
            std::vector<Rule> rules;
            {
                std::scoped_lock lock(m_mutex);
                if (!m_enabled)
                {
                    m_rejected.fetch_add(1, std::memory_order_relaxed);
                    return false;
                }
                const auto found = m_typePolicies.find(typeid(Event));
                if (found != m_typePolicies.end())
                {
                    if (!found->second.enabled)
                    {
                        m_rejected.fetch_add(1, std::memory_order_relaxed);
                        return false;
                    }
                    rules = found->second.rules;
                }
            }

            for (const auto& rule : rules)
            {
                try
                {
                    if (!rule.predicate(&event))
                    {
                        m_rejected.fetch_add(1, std::memory_order_relaxed);
                        return false;
                    }
                }
                catch (...)
                {
                    // A broken condition must never accidentally allow an event.
                    m_rejected.fetch_add(1, std::memory_order_relaxed);
                    return false;
                }
            }

            m_accepted.fetch_add(1, std::memory_order_relaxed);
            return true;
        }

        [[nodiscard]] std::uint64_t AcceptedCount() const noexcept
        {
            return m_accepted.load(std::memory_order_relaxed);
        }

        [[nodiscard]] std::uint64_t RejectedCount() const noexcept
        {
            return m_rejected.load(std::memory_order_relaxed);
        }

        void ResetStatistics() noexcept
        {
            m_accepted.store(0, std::memory_order_relaxed);
            m_rejected.store(0, std::memory_order_relaxed);
        }

    private:
        mutable std::mutex m_mutex;
        bool m_enabled = true;
        std::unordered_map<std::type_index, TypePolicy> m_typePolicies;
        mutable std::atomic<std::uint64_t> m_accepted{0};
        mutable std::atomic<std::uint64_t> m_rejected{0};
    };
}
