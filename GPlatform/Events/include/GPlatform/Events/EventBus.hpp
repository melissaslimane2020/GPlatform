#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <condition_variable>
#include <cstddef>
#include <future>
#include <functional>
#include <mutex>
#include <memory>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "GPlatform/Events/EventMiddlewarePipeline.hpp"
#include "GPlatform/Events/EventFilter.hpp"
#include "GPlatform/Events/EventSchema.hpp"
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

    enum class EventQueueOverflowPolicy : std::uint8_t
    {
        RejectNewest = 0,
        BlockProducer = 1
    };

    struct EventQueueSnapshot
    {
        std::size_t pendingEvents = 0;
        std::size_t capacity = 0;
        std::size_t blockedProducers = 0;
        std::size_t peakPendingEvents = 0;
        std::uint64_t acceptedEvents = 0;
        std::uint64_t rejectedEvents = 0;
        bool atCapacity = false;
    };

    class EventSubscription final
    {
    public:
        EventSubscription() = default;
        EventSubscription(const std::shared_ptr<std::atomic_bool>& active, const std::shared_ptr<std::recursive_mutex>& callbackMutex) noexcept : m_active(active), m_callbackMutex(callbackMutex) {}
        EventSubscription(const EventSubscription&) = delete;
        EventSubscription& operator=(const EventSubscription&) = delete;
        EventSubscription(EventSubscription&& other) noexcept
            : m_active(std::move(other.m_active)), m_callbackMutex(std::move(other.m_callbackMutex)) {}
        EventSubscription& operator=(EventSubscription&& other) noexcept
        {
            if (this != &other) { Reset(); m_active = std::move(other.m_active); m_callbackMutex = std::move(other.m_callbackMutex); }
            return *this;
        }
        ~EventSubscription() { Reset(); }
        void Reset() noexcept
        {
            if (auto active = m_active.lock())
            {
                if (auto callbackMutex = m_callbackMutex.lock())
                {
                    std::scoped_lock invocationLock(*callbackMutex);
                    active->store(false, std::memory_order_release);
                }
                else active->store(false, std::memory_order_release);
            }
            m_active.reset();
            m_callbackMutex.reset();
        }
        [[nodiscard]] bool IsActive() const noexcept
        {
            if (auto active = m_active.lock()) return active->load(std::memory_order_acquire);
            return false;
        }
        explicit operator bool() const noexcept { return IsActive(); }
    private:
        std::weak_ptr<std::atomic_bool> m_active;
        std::weak_ptr<std::recursive_mutex> m_callbackMutex;
    };

    // Typed event delivery with optional explicit route and system destinations.
    // Snapshots retain slots safely while deactivation prevents later invocation.
    // Scoped handles deactivate automatically; inactive registrations are compacted lazily.
    class EventBus final
    {
        struct QueueState
        {
            mutable std::mutex mutex;
            std::condition_variable spaceAvailable;
            std::size_t pending = 0;
            std::size_t capacity = 4096;
            std::size_t blockedProducers = 0;
            std::size_t peakPending = 0;
            std::uint64_t accepted = 0;
            std::uint64_t rejected = 0;
            EventQueueOverflowPolicy policy = EventQueueOverflowPolicy::RejectNewest;
        };

        struct Slot
        {
            std::uint64_t id = 0;
            std::shared_ptr<std::atomic_bool> active = std::make_shared<std::atomic_bool>(true);
            // Serializes invocations of the same listener and coordinates cancellation.
            // Recursive locking permits a listener to unsubscribe itself safely.
            std::shared_ptr<std::recursive_mutex> callbackMutex = std::make_shared<std::recursive_mutex>();
            std::function<void(const void*)> callback;
        };

        struct RouteRegistration
        {
            std::string route;
            std::string targetSystem;
            std::shared_ptr<Slot> slot;
        };

    public:
        EventBus() : m_filter(std::make_shared<EventFilter>()),
            m_queue(std::make_shared<QueueState>()),
            m_middleware(std::make_shared<EventMiddlewarePipeline>()),
            m_schemaRegistry(std::make_shared<EventSchemaRegistry>()) {}
        EventBus(const EventBus&) = delete;
        EventBus& operator=(const EventBus&) = delete;

        template<class Event>
        [[nodiscard]] bool RegisterSchema(std::string* error = nullptr)
        {
            return m_schemaRegistry->Register<Event>(error);
        }

        template<class Event>
        [[nodiscard]] SchemaValidationResult ValidateSchema(
            const Event& event, std::uint32_t incomingVersion = EventSchema<Event>::Version) const
        {
            return m_schemaRegistry->Validate(event, incomingVersion);
        }

        // Composable stages run after schema validation and before filtering/routing.
        [[nodiscard]] EventMiddlewarePipeline& Middleware() noexcept { return *m_middleware; }
        [[nodiscard]] const EventMiddlewarePipeline& Middleware() const noexcept { return *m_middleware; }

        // Configure type-level and predicate-based filtering used by all dispatch paths.
        [[nodiscard]] EventFilter& Filters() noexcept { return *m_filter; }
        [[nodiscard]] const EventFilter& Filters() const noexcept { return *m_filter; }

        // Bounds all outstanding asynchronous event dispatches owned by this bus.
        // Configuration is rejected if it would place the current queue over capacity.
        [[nodiscard]] bool ConfigureQueue(std::size_t capacity,
            EventQueueOverflowPolicy policy = EventQueueOverflowPolicy::RejectNewest) noexcept
        {
            if (capacity == 0 || static_cast<std::uint8_t>(policy) >
                static_cast<std::uint8_t>(EventQueueOverflowPolicy::BlockProducer)) return false;
            std::scoped_lock lock(m_queue->mutex);
            if (capacity < m_queue->pending) return false;
            m_queue->capacity = capacity;
            m_queue->policy = policy;
            m_queue->spaceAvailable.notify_all();
            return true;
        }

        [[nodiscard]] EventQueueSnapshot QueueSnapshot() const noexcept
        {
            std::scoped_lock lock(m_queue->mutex);
            return EventQueueSnapshot{m_queue->pending, m_queue->capacity,
                m_queue->blockedProducers, m_queue->peakPending, m_queue->accepted,
                m_queue->rejected, m_queue->pending >= m_queue->capacity};
        }

        template<class Event, class Function>
        std::uint64_t Subscribe(Function&& function)
        {
            if constexpr (!std::is_invocable_v<Function&, const Event&>)
                static_assert(std::is_invocable_v<Function&, const Event&>,
                    "Event listener must accept const Event&");

            std::scoped_lock lock(m_mutex);
            auto slot = MakeSlot<Event>(std::forward<Function>(function));
            const auto id = slot->id;
            PruneLocked();
            m_slots[typeid(Event)].push_back(std::move(slot));
            return id;
        }

        template<class Event, class Function>
        [[nodiscard]] EventSubscription SubscribeScoped(Function&& function)
        {
            static_assert(std::is_invocable_v<Function&, const Event&>, "Listener must accept const Event&");
            std::scoped_lock lock(m_mutex);
            PruneLocked();
            auto slot = MakeSlot<Event>(std::forward<Function>(function));
            auto active = slot->active;
            auto callbackMutex = slot->callbackMutex;
            m_slots[typeid(Event)].push_back(std::move(slot));
            return EventSubscription(active, callbackMutex);
        }

        // Register a listener for a named route and a concrete target system.
        // Route and system names are exact, case-sensitive identifiers.
        template<class Event, class Function>
        std::uint64_t SubscribeRoute(std::string route, std::string targetSystem,
            Function&& function)
        {
            if (route.empty() || targetSystem.empty())
                throw std::invalid_argument("Event route and target system must not be empty.");

            std::scoped_lock lock(m_mutex);
            auto slot = MakeSlot<Event>(std::forward<Function>(function));
            const auto id = slot->id;
            m_routes[typeid(Event)].push_back(
                RouteRegistration{std::move(route), std::move(targetSystem), std::move(slot)});
            return id;
        }

        template<class Event, class Function>
        [[nodiscard]] EventSubscription SubscribeRouteScoped(std::string route, std::string targetSystem, Function&& function)
        {
            if (route.empty() || targetSystem.empty()) throw std::invalid_argument("Event route and target system must not be empty.");
            static_assert(std::is_invocable_v<Function&, const Event&>, "Listener must accept const Event&");
            std::scoped_lock lock(m_mutex);
            PruneLocked();
            auto slot = MakeSlot<Event>(std::forward<Function>(function));
            auto active = slot->active;
            auto callbackMutex = slot->callbackMutex;
            m_routes[typeid(Event)].push_back(RouteRegistration{std::move(route), std::move(targetSystem), std::move(slot)});
            return EventSubscription(active, callbackMutex);
        }

        std::size_t PruneExpiredSubscriptions() noexcept
        {
            std::scoped_lock lock(m_mutex);
            return PruneLocked();
        }

        [[nodiscard]] std::size_t ActiveSubscriptionCount() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            std::size_t count = 0;
            for (const auto& entry : m_slots)
                for (const auto& slot : entry.second)
                    if (slot->active->load(std::memory_order_acquire)) ++count;
            for (const auto& entry : m_routes)
                for (const auto& registration : entry.second)
                    if (registration.slot->active->load(std::memory_order_acquire)) ++count;
            return count;
        }

        template<class Event>
        void Publish(const Event& event) const
        {
            const auto validation = ValidateSchema(event);
            if (!validation) throw std::invalid_argument(validation.message);
            Event processed = event;
            EventMiddlewareContext context;
            context.schemaVersion = EventSchema<Event>::Version;
            (void)m_middleware->Process(processed, context);
            if (context.cancelled || !ValidateSchema(processed) || !m_filter->Allows(processed)) return;
            const auto snapshot = SnapshotTyped<Event>();
            Dispatch(snapshot, processed);
        }

        template<class Event>
        void PublishVersioned(const Event& event, std::uint32_t incomingVersion) const
        {
            const auto validation = ValidateSchema(event, incomingVersion);
            if (!validation) throw std::invalid_argument(validation.message);
            Event processed = event;
            EventMiddlewareContext context;
            context.schemaVersion = incomingVersion;
            (void)m_middleware->Process(processed, context);
            if (context.cancelled || !ValidateSchema(processed, incomingVersion) || !m_filter->Allows(processed)) return;
            const auto snapshot = SnapshotTyped<Event>();
            Dispatch(snapshot, processed);
        }

        template<class Event>
        [[nodiscard]] std::future<void> PublishVersionedAsync(
            JobSystem& jobs, Event event, std::uint32_t incomingVersion,
            EventPriority priority = EventPriority::Normal) const
        {
            ValidatePriority(priority);
            const auto validation = ValidateSchema(event, incomingVersion);
            if (!validation) throw std::invalid_argument(validation.message);
            auto queueReservation = ReserveQueueSlot(jobs);
            const auto snapshot = SnapshotTyped<Event>();
            const auto filter = m_filter;
            const auto middleware = m_middleware;
            const auto schemaRegistry = m_schemaRegistry;
            return jobs.Submit(static_cast<JobPriority>(priority),
                [snapshot, event = std::move(event), filter, middleware, schemaRegistry, incomingVersion,
                    queueReservation = std::move(queueReservation)]() mutable
                {
                    EventMiddlewareContext context;
                    context.schemaVersion = incomingVersion;
                    (void)middleware->Process(event, context);
                    if (context.cancelled || !schemaRegistry->Validate(event, incomingVersion) || !filter->Allows(event)) return;
                    Dispatch(snapshot, event);
                });
        }

        // Deliver only to listeners registered on the named route.
        template<class Event>
        [[nodiscard]] std::size_t PublishRouted(const std::string& route, const Event& event) const
        {
            if (route.empty()) return 0;
            const auto validation = ValidateSchema(event);
            if (!validation) throw std::invalid_argument(validation.message);
            Event processed = event;
            EventMiddlewareContext context; context.route = route; context.schemaVersion = EventSchema<Event>::Version;
            (void)m_middleware->Process(processed, context);
            if (context.cancelled || !ValidateSchema(processed) || !m_filter->Allows(processed)) return 0;
            const auto snapshot = SnapshotRoute<Event>(route, {});
            return Dispatch(snapshot, processed);
        }

        // Deliver to one system regardless of which named route registered it.
        template<class Event>
        [[nodiscard]] std::size_t PublishToSystem(const std::string& targetSystem,
            const Event& event) const
        {
            if (targetSystem.empty()) return 0;
            const auto validation = ValidateSchema(event);
            if (!validation) throw std::invalid_argument(validation.message);
            Event processed = event;
            EventMiddlewareContext context; context.targetSystem = targetSystem; context.schemaVersion = EventSchema<Event>::Version;
            (void)m_middleware->Process(processed, context);
            if (context.cancelled || !ValidateSchema(processed) || !m_filter->Allows(processed)) return 0;
            const auto snapshot = SnapshotRoute<Event>({}, targetSystem);
            return Dispatch(snapshot, processed);
        }

        // Strict route + system targeting. No other route or system receives the event.
        template<class Event>
        [[nodiscard]] std::size_t PublishToTarget(const std::string& route,
            const std::string& targetSystem, const Event& event) const
        {
            if (route.empty() || targetSystem.empty()) return 0;
            const auto validation = ValidateSchema(event);
            if (!validation) throw std::invalid_argument(validation.message);
            Event processed = event;
            EventMiddlewareContext context; context.route = route; context.targetSystem = targetSystem; context.schemaVersion = EventSchema<Event>::Version;
            (void)m_middleware->Process(processed, context);
            if (context.cancelled || !ValidateSchema(processed) || !m_filter->Allows(processed)) return 0;
            const auto snapshot = SnapshotRoute<Event>(route, targetSystem);
            return Dispatch(snapshot, processed);
        }

        // Asynchronous routed delivery uses the same JobSystem priority queue and
        // evaluates the current filter policy on the worker immediately before dispatch.
        template<class Event>
        [[nodiscard]] std::future<std::size_t> PublishRoutedAsync(JobSystem& jobs,
            std::string route, Event event, EventPriority priority = EventPriority::Normal) const
        {
            if (route.empty()) throw std::invalid_argument("Event route must not be empty.");
            return PublishRouteAsync(jobs, std::move(route), {}, std::move(event), priority);
        }

        template<class Event>
        [[nodiscard]] std::future<std::size_t> PublishToTargetAsync(JobSystem& jobs,
            std::string route, std::string targetSystem, Event event,
            EventPriority priority = EventPriority::Normal) const
        {
            if (route.empty() || targetSystem.empty())
                throw std::invalid_argument("Event route and target system must not be empty.");
            return PublishRouteAsync(jobs, std::move(route), std::move(targetSystem),
                std::move(event), priority);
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
            ValidatePriority(priority);
            const auto validation = ValidateSchema(event);
            if (!validation) throw std::invalid_argument(validation.message);
            auto queueReservation = ReserveQueueSlot(jobs);
            const auto snapshot = SnapshotTyped<Event>();
            const auto filter = m_filter;
            const auto middleware = m_middleware;
            const auto schemaRegistry = m_schemaRegistry;
            return jobs.Submit(static_cast<JobPriority>(priority),
                [snapshot, event = std::move(event), filter, middleware, schemaRegistry, queueReservation = std::move(queueReservation)]() mutable
                {
                    EventMiddlewareContext context;
                    context.schemaVersion = EventSchema<Event>::Version;
                    (void)middleware->Process(event, context);
                    if (context.cancelled || !schemaRegistry->Validate(event, EventSchema<Event>::Version) || !filter->Allows(event)) return;
                    Dispatch(snapshot, event);
                });
        }

        template<class Event>
        bool Unsubscribe(const std::uint64_t id) noexcept
        {
            return UnsubscribeFrom(m_slots, typeid(Event), id);
        }

        template<class Event>
        bool UnsubscribeRoute(const std::uint64_t id) noexcept
        {
            std::shared_ptr<Slot> target;
            {
                std::scoped_lock lock(m_mutex);
                const auto found = m_routes.find(typeid(Event));
                if (found == m_routes.end()) return false;
                for (const auto& registration : found->second)
                    if (registration.slot->id == id) { target = registration.slot; break; }
            }
            if (!target) return false;
            std::scoped_lock invocationLock(*target->callbackMutex);
            return target->active->exchange(false, std::memory_order_acq_rel);
        }

        void Clear() noexcept
        {
            std::vector<std::shared_ptr<Slot>> slots;
            {
                std::scoped_lock lock(m_mutex);
                for (auto& entry : m_slots)
                    slots.insert(slots.end(), entry.second.begin(), entry.second.end());
                for (auto& entry : m_routes)
                    for (auto& registration : entry.second) slots.push_back(registration.slot);
                m_slots.clear();
                m_routes.clear();
            }
            // Never wait for a running callback while holding the registry mutex:
            // callbacks are allowed to subscribe/unsubscribe re-entrantly.
            for (const auto& slot : slots)
            {
                std::scoped_lock invocationLock(*slot->callbackMutex);
                slot->active->store(false, std::memory_order_release);
            }
        }

    private:
        // A reservation counts queued and currently executing dispatches. Its shared
        // lifetime ends only when the submitted task is destroyed after completion.
        std::shared_ptr<void> ReserveQueueSlot(JobSystem& jobs) const
        {
            const auto state = m_queue;
            std::unique_lock lock(state->mutex);
            if (state->pending >= state->capacity)
            {
                if (state->policy == EventQueueOverflowPolicy::BlockProducer &&
                    jobs.CurrentWorkerIndex() == JobSystem::ExternalThreadIndex)
                {
                    ++state->blockedProducers;
                    state->spaceAvailable.wait(lock, [&state]
                    {
                        return state->pending < state->capacity ||
                            state->policy != EventQueueOverflowPolicy::BlockProducer;
                    });
                    --state->blockedProducers;
                    if (state->pending >= state->capacity)
                    {
                        ++state->rejected;
                        throw std::overflow_error("Event queue backpressure policy changed while producer was blocked.");
                    }
                }
                else
                {
                    ++state->rejected;
                    throw std::overflow_error("Event queue capacity reached; asynchronous event rejected.");
                }
            }
            ++state->pending;
            ++state->accepted;
            state->peakPending = (std::max)(state->peakPending, state->pending);
            return std::shared_ptr<void>(state.get(), [state](void*)
            {
                {
                    std::scoped_lock queueLock(state->mutex);
                    if (state->pending > 0) --state->pending;
                }
                state->spaceAvailable.notify_one();
            });
        }

        template<class Event, class Function>
        std::shared_ptr<Slot> MakeSlot(Function&& function)
        {
            auto slot = std::make_shared<Slot>();
            slot->id = ++m_nextId;
            slot->callback = [fn = std::forward<Function>(function)](const void* event) mutable
            {
                fn(*static_cast<const Event*>(event));
            };
            return slot;
        }

        static void ValidatePriority(EventPriority priority)
        {
            if (static_cast<std::uint8_t>(priority) >
                static_cast<std::uint8_t>(EventPriority::Background))
                throw std::invalid_argument("Invalid event priority");
        }

        template<class Event>
        std::vector<std::shared_ptr<Slot>> SnapshotTyped() const
        {
            std::scoped_lock lock(m_mutex);
            const_cast<EventBus*>(this)->PruneLocked();
            const auto found = m_slots.find(typeid(Event));
            return found == m_slots.end() ? std::vector<std::shared_ptr<Slot>>{} : found->second;
        }

        template<class Event>
        std::vector<std::shared_ptr<Slot>> SnapshotRoute(
            const std::string& route, const std::string& targetSystem) const
        {
            std::vector<std::shared_ptr<Slot>> snapshot;
            std::scoped_lock lock(m_mutex);
            const_cast<EventBus*>(this)->PruneLocked();
            const auto found = m_routes.find(typeid(Event));
            if (found == m_routes.end()) return snapshot;
            for (const auto& registration : found->second)
            {
                if ((!route.empty() && registration.route != route) ||
                    (!targetSystem.empty() && registration.targetSystem != targetSystem))
                    continue;
                snapshot.push_back(registration.slot);
            }
            return snapshot;
        }

        template<class Event>
        static std::size_t Dispatch(const std::vector<std::shared_ptr<Slot>>& snapshot,
            const Event& event)
        {
            std::size_t delivered = 0;
            for (const auto& slot : snapshot)
            {
                std::scoped_lock invocationLock(*slot->callbackMutex);
                if (!slot->active->load(std::memory_order_acquire)) continue;
                try
                {
                    slot->callback(&event);
                    ++delivered;
                }
                catch (...)
                {
                    // A failing destination is isolated; remaining destinations still run.
                }
            }
            return delivered;
        }

        template<class Event>
        std::future<std::size_t> PublishRouteAsync(JobSystem& jobs, std::string route,
            std::string targetSystem, Event event, EventPriority priority) const
        {
            ValidatePriority(priority);
            const auto validation = ValidateSchema(event);
            if (!validation) throw std::invalid_argument(validation.message);
            auto queueReservation = ReserveQueueSlot(jobs);
            const auto snapshot = SnapshotRoute<Event>(route, targetSystem);
            const auto filter = m_filter;
            const auto middleware = m_middleware;
            const auto schemaRegistry = m_schemaRegistry;
            return jobs.Submit(static_cast<JobPriority>(priority),
                [snapshot, event = std::move(event), filter, middleware, schemaRegistry, route, targetSystem,
                    queueReservation = std::move(queueReservation)]() mutable -> std::size_t
                {
                    EventMiddlewareContext context; context.route = route; context.targetSystem = targetSystem;
                    context.schemaVersion = EventSchema<Event>::Version;
                    (void)middleware->Process(event, context);
                    if (context.cancelled || !schemaRegistry->Validate(event, EventSchema<Event>::Version) || !filter->Allows(event)) return 0;
                    return Dispatch(snapshot, event);
                });
        }

        template<class Map>
        bool UnsubscribeFrom(Map& map, const std::type_index& type, std::uint64_t id) noexcept
        {
            std::shared_ptr<Slot> target;
            {
                std::scoped_lock lock(m_mutex);
                const auto found = map.find(type);
                if (found == map.end()) return false;
                for (const auto& slot : found->second)
                    if (slot->id == id) { target = slot; break; }
            }
            if (!target) return false;
            std::scoped_lock invocationLock(*target->callbackMutex);
            return target->active->exchange(false, std::memory_order_acq_rel);
        }

        mutable std::mutex m_mutex;
        mutable std::unordered_map<std::type_index, std::vector<std::shared_ptr<Slot>>> m_slots;
        std::unordered_map<std::type_index, std::vector<RouteRegistration>> m_routes;
        std::shared_ptr<EventFilter> m_filter;
        std::shared_ptr<QueueState> m_queue;
        std::shared_ptr<EventMiddlewarePipeline> m_middleware;
        std::shared_ptr<EventSchemaRegistry> m_schemaRegistry;
        std::uint64_t m_nextId = 0;
    };
}
