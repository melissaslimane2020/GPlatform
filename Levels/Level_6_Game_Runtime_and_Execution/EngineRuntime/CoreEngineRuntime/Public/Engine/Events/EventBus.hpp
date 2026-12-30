#pragma once

#include "GPlatform/Events/EventBus.hpp"
#include "GPlatform/Events/EventSubscription.hpp"

#include <memory>
#include <stdexcept>
#include <utility>

namespace Engine
{
    // Engine-facing lifecycle adapter over the canonical Level 1 EventBus.
    // The underlying bus owns dispatch, subscriptions, workers and shutdown.
    class EventBus
    {
    public:
        EventBus() = default;
        EventBus(const EventBus&) = delete;
        EventBus& operator=(const EventBus&) = delete;
        EventBus(EventBus&&) = delete;
        EventBus& operator=(EventBus&&) = delete;
        ~EventBus() = default;

        [[nodiscard]] bool start() noexcept
        {
            if (m_bus) return true;
            try
            {
                m_bus = std::make_unique<GPlatform::Events::EventBus>();
                return true;
            }
            catch (...)
            {
                return false;
            }
        }

        void stop() noexcept { m_bus.reset(); }
        [[nodiscard]] bool running() const noexcept { return static_cast<bool>(m_bus); }

        template<class T, class Callback>
        [[nodiscard]] auto subscribe(Callback&& callback,
            GPlatform::Events::EventSubscriptionOptions options = {})
        {
            return Ensure().Subscribe<T>(std::forward<Callback>(callback), std::move(options));
        }

        template<class T>
        [[nodiscard]] bool unsubscribe(GPlatform::Events::EventSubscription& subscription) noexcept
        {
            if (!subscription.IsActive()) return false;
            subscription.Reset();
            return true;
        }

        template<class T>
        [[nodiscard]] auto publish(const T& event,
            GPlatform::Events::EventContext context = {},
            GPlatform::Events::EventPrincipal principal = {})
        {
            return Ensure().Publish<T>(event, std::move(context), std::move(principal));
        }

        template<class T, class Callback>
        [[nodiscard]] auto Subscribe(Callback&& callback,
            GPlatform::Events::EventSubscriptionOptions options = {})
        {
            return subscribe<T>(std::forward<Callback>(callback), std::move(options));
        }

        template<class T>
        [[nodiscard]] auto Publish(const T& event,
            GPlatform::Events::EventContext context = {},
            GPlatform::Events::EventPrincipal principal = {})
        {
            return publish<T>(event, std::move(context), std::move(principal));
        }

    private:
        GPlatform::Events::EventBus& Ensure()
        {
            if (!m_bus && !start())
                throw std::runtime_error("Engine EventBus could not start the Foundation dispatcher.");
            return *m_bus;
        }

        std::unique_ptr<GPlatform::Events::EventBus> m_bus;
    };
}
