#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace GPlatform::Core
{
    enum class RuntimeLifecycleState
    {
        Cold,
        Starting,
        Running,
        Stopping,
        Stopped,
        Faulted
    };

    enum class RuntimeEventKind
    {
        StartupBeginning,
        EngineStarted,
        ShutdownBeginning,
        EngineStopped,
        StateChanged,
        SystemError,
        FaultReported
    };

    struct RuntimeEvent
    {
        std::uint64_t sequence = 0;
        RuntimeEventKind kind = RuntimeEventKind::StateChanged;
        RuntimeLifecycleState previousState = RuntimeLifecycleState::Cold;
        RuntimeLifecycleState state = RuntimeLifecycleState::Cold;
        std::string subsystem;
        std::string message;
        std::chrono::system_clock::time_point timestamp{};
        std::thread::id publisherThread{};
    };

    // Serializes runtime-wide lifecycle, state and fault events. Publishers may
    // call Publish recursively: nested events are queued and delivered only after
    // the current event reaches every active observer. No observer runs under
    // the internal mutex, and one observer cannot prevent delivery to the rest.
    class RuntimeEventOrchestrator final
    {
        struct Listener
        {
            std::uint64_t id = 0;
            bool active = true;
            std::function<void(const RuntimeEvent&)> callback;
        };

    public:
        using Callback = std::function<void(const RuntimeEvent&)>;
        using ObserverFailureHandler =
            std::function<void(const RuntimeEvent&, const std::string&)>;

        explicit RuntimeEventOrchestrator(std::size_t queueCapacity = 4096)
            : m_queueCapacity(queueCapacity == 0 ? 1 : queueCapacity) {}

        RuntimeEventOrchestrator(const RuntimeEventOrchestrator&) = delete;
        RuntimeEventOrchestrator& operator=(const RuntimeEventOrchestrator&) = delete;

        [[nodiscard]] std::uint64_t Subscribe(Callback callback)
        {
            if (!callback) return 0;
            std::scoped_lock lock(m_mutex);
            auto listener = std::make_shared<Listener>();
            listener->id = ++m_nextListenerId;
            listener->callback = std::move(callback);
            m_listeners.push_back(std::move(listener));
            return m_nextListenerId;
        }

        [[nodiscard]] bool Unsubscribe(std::uint64_t id) noexcept
        {
            if (id == 0) return false;
            std::scoped_lock lock(m_mutex);
            for (const auto& listener : m_listeners)
            {
                if (listener->id == id && listener->active)
                {
                    listener->active = false;
                    return true;
                }
            }
            return false;
        }

        void SetObserverFailureHandler(ObserverFailureHandler handler)
        {
            std::scoped_lock lock(m_mutex);
            m_failureHandler = std::move(handler);
        }

        [[nodiscard]] bool Publish(RuntimeEvent event)
        {
            {
                std::scoped_lock lock(m_mutex);
                if (m_pending.size() >= m_queueCapacity)
                {
                    ++m_droppedEvents;
                    return false;
                }
                event.sequence = ++m_nextSequence;
                if (event.timestamp.time_since_epoch().count() == 0)
                    event.timestamp = std::chrono::system_clock::now();
                if (event.publisherThread == std::thread::id{})
                    event.publisherThread = std::this_thread::get_id();
                m_pending.push_back(std::move(event));
                if (m_dispatching) return true;
                m_dispatching = true;
            }

            try
            {
                DispatchPending();
            }
            catch (...)
            {
                std::scoped_lock lock(m_mutex);
                m_dispatching = false;
                throw;
            }
            return true;
        }

        [[nodiscard]] std::uint64_t LastSequence() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_nextSequence;
        }

        [[nodiscard]] std::size_t PendingCount() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_pending.size();
        }

        [[nodiscard]] std::size_t DroppedEventCount() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_droppedEvents;
        }

        [[nodiscard]] std::size_t ObserverFailureCount() const noexcept
        {
            std::scoped_lock lock(m_mutex);
            return m_observerFailures;
        }

        void Clear() noexcept
        {
            std::scoped_lock lock(m_mutex);
            for (const auto& listener : m_listeners) listener->active = false;
            m_listeners.clear();
            m_pending.clear();
            m_failureHandler = {};
        }

    private:
        void DispatchPending()
        {
            for (;;)
            {
                RuntimeEvent event;
                std::vector<std::shared_ptr<Listener>> listeners;
                ObserverFailureHandler failureHandler;
                {
                    std::scoped_lock lock(m_mutex);
                    if (m_pending.empty())
                    {
                        m_dispatching = false;
                        return;
                    }
                    event = std::move(m_pending.front());
                    m_pending.pop_front();
                    listeners = m_listeners;
                    failureHandler = m_failureHandler;
                }

                for (const auto& listener : listeners)
                {
                    bool active = false;
                    {
                        std::scoped_lock lock(m_mutex);
                        active = listener->active;
                    }
                    if (!active) continue;
                    try
                    {
                        listener->callback(event);
                    }
                    catch (const std::exception& error)
                    {
                        RecordObserverFailure(event, error.what(), failureHandler);
                    }
                    catch (...)
                    {
                        RecordObserverFailure(event, "Runtime event observer threw a non-standard exception.",
                            failureHandler);
                    }
                }
            }
        }

        void RecordObserverFailure(const RuntimeEvent& event, const std::string& message,
            const ObserverFailureHandler& failureHandler) noexcept
        {
            {
                std::scoped_lock lock(m_mutex);
                ++m_observerFailures;
            }
            if (failureHandler)
            {
                try { failureHandler(event, message); }
                catch (...) {}
            }
        }

        mutable std::mutex m_mutex;
        std::vector<std::shared_ptr<Listener>> m_listeners;
        std::deque<RuntimeEvent> m_pending;
        ObserverFailureHandler m_failureHandler;
        const std::size_t m_queueCapacity;
        std::uint64_t m_nextListenerId = 0;
        std::uint64_t m_nextSequence = 0;
        std::size_t m_droppedEvents = 0;
        std::size_t m_observerFailures = 0;
        bool m_dispatching = false;
    };
}
