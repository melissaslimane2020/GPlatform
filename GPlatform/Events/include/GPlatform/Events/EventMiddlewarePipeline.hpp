#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    enum class EventMiddlewareFailurePolicy : std::uint8_t { Continue = 0, Abort = 1 };

    struct EventMiddlewareContext
    {
        std::string route;
        std::string targetSystem;
        std::uint32_t schemaVersion = 1;
        bool cancelled = false;
        std::string cancellationReason;
    };

    struct EventMiddlewareStatistics
    {
        std::uint64_t executions = 0;
        std::uint64_t failures = 0;
        std::uint64_t cancellations = 0;
        std::uint64_t shortCircuits = 0;
    };

    struct EventMiddlewareResult
    {
        std::size_t executedStages = 0;
        std::size_t failedStages = 0;
        bool cancelled = false;
        bool aborted = false;
    };

    // Thread-safe typed registry. Each publication takes an ordered snapshot,
    // so concurrent registration/removal cannot invalidate an in-flight chain.
    class EventMiddlewarePipeline final
    {
        struct StageBase
        {
            virtual ~StageBase() = default;
            std::uint64_t id = 0;
            int order = 0;
            std::string name;
        };

        template<class Event>
        struct Stage final : StageBase
        {
            using Next = std::function<void()>;
            std::function<void(Event&, EventMiddlewareContext&, const Next&)> invoke;
        };

    public:
        template<class Event, class Function>
        std::uint64_t Add(std::string name, int order, Function&& function)
        {
            if (name.empty()) throw std::invalid_argument("Event middleware name must not be empty.");
            static_assert(std::is_invocable_v<Function&, Event&, EventMiddlewareContext&,
                const std::function<void()>&>,
                "Middleware must accept (Event&, EventMiddlewareContext&, const Next&).");
            auto stage = std::make_shared<Stage<Event>>();
            stage->name = std::move(name);
            stage->order = order;
            stage->invoke = std::forward<Function>(function);
            std::scoped_lock lock(m_mutex);
            auto& stages = m_stages[typeid(Event)];
            for (const auto& existing : stages)
                if (existing->name == stage->name)
                    throw std::invalid_argument("Duplicate middleware name for this event type.");
            stage->id = ++m_nextId;
            stages.push_back(stage);
            std::stable_sort(stages.begin(), stages.end(), [](const auto& left, const auto& right)
            {
                return left->order < right->order || (left->order == right->order && left->id < right->id);
            });
            return stage->id;
        }

        template<class Event>
        bool Remove(std::uint64_t id) noexcept
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_stages.find(typeid(Event));
            if (found == m_stages.end()) return false;
            auto& stages = found->second;
            const auto oldSize = stages.size();
            stages.erase(std::remove_if(stages.begin(), stages.end(),
                [id](const auto& stage) { return stage->id == id; }), stages.end());
            const bool removed = stages.size() != oldSize;
            if (stages.empty()) m_stages.erase(found);
            return removed;
        }

        template<class Event>
        bool RemoveByName(const std::string& name) noexcept
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_stages.find(typeid(Event));
            if (found == m_stages.end()) return false;
            auto& stages = found->second;
            const auto oldSize = stages.size();
            stages.erase(std::remove_if(stages.begin(), stages.end(),
                [&name](const auto& stage) { return stage->name == name; }), stages.end());
            const bool removed = stages.size() != oldSize;
            if (stages.empty()) m_stages.erase(found);
            return removed;
        }

        template<class Event>
        [[nodiscard]] std::size_t StageCount() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            const auto found = m_stages.find(typeid(Event));
            return found == m_stages.end() ? 0 : found->second.size();
        }

        void SetFailurePolicy(EventMiddlewareFailurePolicy policy) noexcept
        {
            m_failurePolicy.store(policy, std::memory_order_release);
        }

        [[nodiscard]] EventMiddlewareFailurePolicy FailurePolicy() const noexcept
        {
            return m_failurePolicy.load(std::memory_order_acquire);
        }

        template<class Event>
        EventMiddlewareResult Process(Event& event, EventMiddlewareContext& context) const
        {
            std::vector<std::shared_ptr<Stage<Event>>> snapshot;
            {
                std::scoped_lock lock(m_mutex);
                const auto found = m_stages.find(typeid(Event));
                if (found != m_stages.end())
                {
                    snapshot.reserve(found->second.size());
                    for (const auto& stage : found->second)
                        snapshot.push_back(std::static_pointer_cast<Stage<Event>>(stage));
                }
            }

            EventMiddlewareResult result;
            const auto policy = FailurePolicy();
            std::function<void(std::size_t)> run;
            run = [&](std::size_t index)
            {
                if (context.cancelled || index >= snapshot.size() || result.aborted) return;
                const auto& stage = snapshot[index];
                bool nextCalled = false;
                const typename Stage<Event>::Next next = [&]
                {
                    if (nextCalled) throw std::logic_error("Middleware continuation may be called only once.");
                    nextCalled = true;
                    run(index + 1);
                };
                ++result.executedStages;
                try
                {
                    stage->invoke(event, context, next);
                    if (!nextCalled && !context.cancelled)
                        m_shortCircuits.fetch_add(1, std::memory_order_relaxed);
                }
                catch (...)
                {
                    ++result.failedStages;
                    if (policy == EventMiddlewareFailurePolicy::Abort)
                    {
                        result.aborted = true;
                        context.cancelled = true;
                        context.cancellationReason = "middleware stage failed under Abort policy";
                        return;
                    }
                    if (!nextCalled && !context.cancelled) run(index + 1);
                }
            };
            run(0);
            result.cancelled = context.cancelled;
            m_executions.fetch_add(result.executedStages, std::memory_order_relaxed);
            m_failures.fetch_add(result.failedStages, std::memory_order_relaxed);
            if (result.cancelled) m_cancellations.fetch_add(1, std::memory_order_relaxed);
            return result;
        }

        [[nodiscard]] EventMiddlewareStatistics Statistics() const noexcept
        {
            return {m_executions.load(std::memory_order_relaxed),
                m_failures.load(std::memory_order_relaxed),
                m_cancellations.load(std::memory_order_relaxed),
                m_shortCircuits.load(std::memory_order_relaxed)};
        }

        void Clear() noexcept
        {
            std::scoped_lock lock(m_mutex);
            m_stages.clear();
        }

    private:
        mutable std::mutex m_mutex;
        std::unordered_map<std::type_index, std::vector<std::shared_ptr<StageBase>>> m_stages;
        std::uint64_t m_nextId = 0;
        std::atomic<EventMiddlewareFailurePolicy> m_failurePolicy{EventMiddlewareFailurePolicy::Continue};
        mutable std::atomic<std::uint64_t> m_executions{0};
        mutable std::atomic<std::uint64_t> m_failures{0};
        mutable std::atomic<std::uint64_t> m_cancellations{0};
        mutable std::atomic<std::uint64_t> m_shortCircuits{0};
    };
}
