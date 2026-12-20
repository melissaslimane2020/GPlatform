#pragma once

#include "EventBusConfig.hpp"
#include "EventContext.hpp"
#include "EventMetrics.hpp"
#include "EventMiddlewarePipeline.hpp"
#include "EventQueue.hpp"
#include "EventResult.hpp"
#include "EventSchemaRegistry.hpp"
#include "EventSubscription.hpp"
#include "EventSubscriptionOptions.hpp"
#include "EventRouter.hpp"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace GPlatform::Events {

enum class EventBusState {
    Created,
    Running,
    Stopping,
    Stopped
};

struct EventBusSnapshot {
    EventBusState state = EventBusState::Created;
    EventMetricsSnapshot metrics{};
    EventQueueMetricsSnapshot queueMetrics{};
    std::size_t subscriptions = 0;
    std::size_t queued = 0;
};

class EventBus final {
    struct Slot {
        std::shared_ptr<std::atomic_bool> active =
            std::make_shared<std::atomic_bool>(true);
        // This mutex protects admission only. It is never held while invoking
        // user code, which prevents cross-subscription lock-order deadlocks.
        std::shared_ptr<std::recursive_mutex> admissionGate =
            std::make_shared<std::recursive_mutex>();
        std::condition_variable_any idle;
        std::size_t inFlight = 0;
        std::function<void(const void*)> callback;
        EventSubscriptionOptions options;
    };

    struct State {
        mutable std::mutex mutex;
        std::unordered_map<std::type_index, std::vector<std::shared_ptr<Slot>>> slots;
        EventBusConfig config;
        EventQueue queue;
        EventMetrics metrics;
        EventSchemaRegistry schemas;
        EventRouter router;
        EventMiddlewarePipeline middleware;
        std::atomic<EventBusState> lifecycle{EventBusState::Created};
        std::atomic_bool stopping{false};
        std::vector<std::thread> workers;

        explicit State(EventBusConfig value)
            : config(value), queue(value.queue) {}
    };

public:
    explicit EventBus(EventBusConfig config = {})
        : state_(std::make_shared<State>(config)) {
        if (!config.Valid()) {
            throw std::invalid_argument("Invalid event bus configuration");
        }

        state_->lifecycle.store(EventBusState::Running, std::memory_order_release);
        try {
            for (std::size_t i = 0; i < config.workerCount; ++i) {
                state_->workers.emplace_back([state = state_] {
                    Worker(state);
                });
            }
        } catch (...) {
            state_->stopping.store(true, std::memory_order_release);
            state_->queue.Close(false);
            for (auto& worker : state_->workers) {
                if (worker.joinable()) {
                    worker.join();
                }
            }
            throw;
        }
    }

    EventBus(const EventBus&) = delete;
    EventBus& operator=(const EventBus&) = delete;

    ~EventBus() {
        Shutdown(true);
    }

    // Each Publish snapshots the current registrations, then invokes listeners
    // by ascending priority while preserving registration order for ties.
    // Subscription changes during a callback affect nested and later publishes,
    // not the dispatch snapshot that is already in progress.
    template<class T, class F>
    EventSubscription Subscribe(F&& listener, EventSubscriptionOptions options = {}) {
        using Listener = std::decay_t<F>;
        static_assert(
            std::is_invocable_v<Listener&, const T&>,
            "Listener must accept const T&");

        auto slot = std::make_shared<Slot>();
        slot->options = options;

        auto callback = std::make_shared<Listener>(
            std::forward<F>(listener));
        slot->callback = [callback](const void* event) {
            std::invoke(*callback, *static_cast<const T*>(event));
        };

        {
            std::scoped_lock lock(state_->mutex);
            if (state_->stopping.load(std::memory_order_acquire)) {
                throw std::runtime_error("Event bus is stopping");
            }

            auto& registrations = state_->slots[typeid(T)];
            std::erase_if(registrations, [](const auto& existing) {
                std::scoped_lock admissionLock(*existing->admissionGate);
                return !existing->active->load(std::memory_order_acquire) &&
                       existing->inFlight == 0;
            });
            registrations.push_back(slot);
        }

        return EventSubscription(slot->active, slot->admissionGate);
    }

    template<class T, class Predicate, class F>
    EventSubscription SubscribeFiltered(
        Predicate predicate,
        F&& listener,
        EventSubscriptionOptions options = {}) {
        return Subscribe<T>(
            [predicate = std::move(predicate),
             callback = std::forward<F>(listener)](const T& event) mutable {
                if (predicate(event)) {
                    callback(event);
                }
            },
            options);
    }

    // Listener order is deterministic within this publication. Concurrent
    // publications are independent and do not imply a global completion order.
    template<class T>
    EventResult Publish(const T& event, EventContext context = {}) {
        return Dispatch<T>(state_, event, context, false);
    }

    template<class T>
    EventResult PublishAsync(
        T event,
        EventContext context = {},
        std::function<void(const EventResult&)> completion = {}) {
        auto state = state_;
        if (state->stopping.load(std::memory_order_acquire)) {
            return EventResult::Failure(
                EventStatus::Stopped, "Event bus is stopping");
        }

        auto payload = std::make_shared<T>(std::move(event));
        const bool accepted = state->queue.Push(
            [state, payload, context = std::move(context),
             completion = std::move(completion)]() mutable {
                const auto result = Dispatch<T>(state, *payload, context, true);
                if (completion) {
                    try {
                        completion(result);
                    } catch (...) {
                        state->metrics.Failed();
                    }
                }
            });

        if (!accepted) {
            return EventResult::Failure(
                EventStatus::QueueFull, "Event queue is full or closed");
        }

        state->metrics.Queued();
        return {EventStatus::AcceptedQueued, 0, "accepted into bounded queue"};
    }

    EventMiddlewarePipeline& Middleware() noexcept {
        return state_->middleware;
    }

    EventSchemaRegistry& Schemas() noexcept {
        return state_->schemas;
    }

    EventRouter& Router() noexcept { return state_->router; }

    EventMetricsSnapshot Metrics() const noexcept {
        return state_->metrics.Snapshot();
    }

    EventBusSnapshot Snapshot() const {
        EventBusSnapshot snapshot;
        snapshot.state = state_->lifecycle.load(std::memory_order_acquire);
        snapshot.metrics = Metrics();
        snapshot.queueMetrics = state_->queue.Metrics();

        {
            std::scoped_lock lock(state_->mutex);
            for (const auto& [type, registrations] : state_->slots) {
                (void)type;
                for (const auto& slot : registrations) {
                    if (slot->active->load(std::memory_order_acquire)) {
                        ++snapshot.subscriptions;
                    }
                }
            }
        }

        snapshot.queued = state_->queue.Size();
        return snapshot;
    }

    void Shutdown(bool drain = true) noexcept {
        if (!state_ ||
            state_->stopping.exchange(true, std::memory_order_acq_rel)) {
            return;
        }

        state_->lifecycle.store(EventBusState::Stopping, std::memory_order_release);
        state_->queue.Close(drain);

        for (auto& worker : state_->workers) {
            if (!worker.joinable()) {
                continue;
            }

            if (worker.get_id() == std::this_thread::get_id()) {
                worker.detach();
            } else {
                worker.join();
            }
        }
        state_->workers.clear();

        // Never wait for a slot's admission mutex while holding the registry
        // mutex. A callback may attempt Subscribe while shutdown is underway;
        // Subscribe will reject it after acquiring the registry mutex.
        std::vector<std::shared_ptr<Slot>> slotsToDeactivate;
        {
            std::scoped_lock registryLock(state_->mutex);
            for (auto& [type, registrations] : state_->slots) {
                (void)type;
                slotsToDeactivate.insert(
                    slotsToDeactivate.end(),
                    registrations.begin(),
                    registrations.end());
            }
            state_->slots.clear();
        }

        for (const auto& slot : slotsToDeactivate) {
            std::scoped_lock admissionLock(*slot->admissionGate);
            slot->active->store(false, std::memory_order_release);
        }

        // External shutdown waits for callbacks already admitted to finish.
        // Reentrant shutdown skips quiescence waiting to avoid waiting on its
        // own callback; already-admitted callbacks may then finish afterwards.
        if (callbackDepth_ == 0) {
            for (const auto& slot : slotsToDeactivate) {
                std::unique_lock admissionLock(*slot->admissionGate);
                slot->idle.wait(admissionLock, [&] {
                    return slot->inFlight == 0;
                });
            }
        }

        state_->lifecycle.store(EventBusState::Stopped, std::memory_order_release);
    }

private:
    template<class T>
    static EventResult Dispatch(
        const std::shared_ptr<State>& state,
        const T& event,
        const EventContext& context,
        bool allowDuringDrain) {
        if (state->stopping.load(std::memory_order_acquire) &&
            !allowDuringDrain) {
            return EventResult::Failure(
                EventStatus::Stopped, "Event bus is stopped");
        }

        if (!state->router.Allows(std::type_index(typeid(T)), context.channel)) {
            state->metrics.Rejected();
            return EventResult::Failure(EventStatus::Rejected, "No configured route matches the event channel");
        }

        std::string validationError;
        try {
            if (state->config.validateSchemas &&
                !state->schemas.Validate(event, context.schemaVersion, validationError)) {
                state->metrics.Rejected();
                return EventResult::Failure(
                    EventStatus::ValidationFailed, validationError);
            }
        } catch (const std::exception& exception) {
            state->metrics.Rejected();
            return EventResult::Failure(
                EventStatus::ValidationFailed, exception.what());
        } catch (...) {
            state->metrics.Rejected();
            return EventResult::Failure(
                EventStatus::ValidationFailed,
                "Schema validator threw an unknown exception");
        }

        std::vector<std::shared_ptr<Slot>> slots;
        {
            std::scoped_lock lock(state->mutex);
            const auto found = state->slots.find(typeid(T));
            if (found != state->slots.end()) {
                slots = found->second;
            }
        }

        // Lower enum values have higher priority. stable_sort preserves
        // registration order among listeners with equal priority.
        std::stable_sort(
            slots.begin(),
            slots.end(),
            [](const auto& left, const auto& right) {
                return left->options.priority < right->options.priority;
            });

        const auto terminal = [&]() {
            EventResult result{EventStatus::NoSubscribers, 0, {}};
            bool failed = false;

            for (const auto& slot : slots) {
                if (!slot->options.Matches(context)) continue;
                bool admitted = false;
                {
                    std::scoped_lock admissionLock(*slot->admissionGate);
                    if (slot->active->load(std::memory_order_acquire)) {
                        // A once-listener is consumed at admission, so two
                        // concurrent publishers cannot invoke it twice.
                        if (slot->options.once) {
                            slot->active->store(
                                false, std::memory_order_release);
                        }
                        ++slot->inFlight;
                        admitted = true;
                    }
                }

                if (!admitted) {
                    continue;
                }

                // RAII releases the in-flight count even if failure reporting
                // itself throws (for example, while allocating an error string).
                InFlightGuard inFlightScope(slot);
                // User code must run outside both registry and admission locks.
                {
                    CallbackDepthGuard callbackScope;
                    try {
                        slot->callback(&event);
                        ++result.delivered;
                    } catch (const std::exception& exception) {
                        failed = true;
                        result.message = exception.what();
                        state->metrics.Failed();
                    } catch (...) {
                        failed = true;
                        result.message = "Unknown listener exception";
                        state->metrics.Failed();
                    }
                }
            }

            result.status = failed
                ? EventStatus::ListenerFailed
                : (result.delivered
                    ? EventStatus::Delivered
                    : EventStatus::NoSubscribers);
            state->metrics.Delivered(result.delivered);

            {
                std::scoped_lock registryLock(state->mutex);
                const auto found = state->slots.find(typeid(T));
                if (found != state->slots.end()) {
                    std::erase_if(found->second, [](const auto& slot) {
                        std::scoped_lock admissionLock(*slot->admissionGate);
                        return !slot->active->load(std::memory_order_acquire) &&
                               slot->inFlight == 0;
                    });
                    if (found->second.empty()) {
                        state->slots.erase(found);
                    }
                }
            }

            return result;
        };

        state->metrics.Published();
        try {
            return state->middleware.Execute(context, terminal);
        } catch (const std::exception& exception) {
            state->metrics.Failed();
            return EventResult::Failure(
                EventStatus::ListenerFailed, exception.what());
        } catch (...) {
            state->metrics.Failed();
            return EventResult::Failure(
                EventStatus::ListenerFailed,
                "Middleware threw an unknown exception");
        }
    }

    struct InFlightGuard {
        explicit InFlightGuard(const std::shared_ptr<Slot>& value)
            : slot(value) {}

        ~InFlightGuard() {
            std::scoped_lock admissionLock(*slot->admissionGate);
            --slot->inFlight;
            if (slot->inFlight == 0) {
                slot->idle.notify_all();
            }
        }

        std::shared_ptr<Slot> slot;
    };

    struct CallbackDepthGuard {
        CallbackDepthGuard() { ++callbackDepth_; }
        ~CallbackDepthGuard() { --callbackDepth_; }
    };

    inline static thread_local std::size_t callbackDepth_ = 0;

    static void Worker(const std::shared_ptr<State>& state) {
        std::function<void()> task;
        while (state->queue.WaitPop(task)) {
            try {
                task();
            } catch (...) {
                state->metrics.Failed();
            }
        }
    }

    std::shared_ptr<State> state_;
};

} // namespace GPlatform::Events
