#pragma once

#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace GPlatform::Runtime
{
    inline constexpr std::uint32_t RuntimePluginAbiVersion = 1;
    inline constexpr std::uint32_t RuntimePluginEngineApiVersion = 1;

    enum class RuntimePluginCapability : std::uint64_t
    {
        None = 0,
        RuntimeSystems = 1ULL << 0U,
        Events = 1ULL << 1U
    };

    [[nodiscard]] constexpr RuntimePluginCapability operator|(
        RuntimePluginCapability left, RuntimePluginCapability right) noexcept
    {
        return static_cast<RuntimePluginCapability>(
            static_cast<std::uint64_t>(left) | static_cast<std::uint64_t>(right));
    }

    [[nodiscard]] constexpr RuntimePluginCapability operator&(
        RuntimePluginCapability left, RuntimePluginCapability right) noexcept
    {
        return static_cast<RuntimePluginCapability>(
            static_cast<std::uint64_t>(left) & static_cast<std::uint64_t>(right));
    }

    [[nodiscard]] constexpr bool HasPluginCapability(
        RuntimePluginCapability value, RuntimePluginCapability required) noexcept
    {
        return (static_cast<std::uint64_t>(value) &
            static_cast<std::uint64_t>(required)) == static_cast<std::uint64_t>(required);
    }

    // Native plugins execute in-process. This gate prevents callbacks from
    // entering plugin code once unload starts and lets unload wait for callbacks
    // already in flight. It is not an OS security sandbox.
    class RuntimePluginCallbackGate final
    {
    public:
        [[nodiscard]] bool Enter()
        {
            std::scoped_lock lock(m_mutex);
            if (!m_accepting) return false;
            ++m_active;
            return true;
        }

        void Leave() noexcept
        {
            std::scoped_lock lock(m_mutex);
            if (m_active > 0) --m_active;
            if (m_active == 0) m_idle.notify_all();
        }

        void StopAndWait() noexcept
        {
            std::unique_lock lock(m_mutex);
            m_accepting = false;
            m_idle.wait(lock, [this] { return m_active == 0; });
        }

    private:
        std::mutex m_mutex;
        std::condition_variable m_idle;
        std::size_t m_active = 0;
        bool m_accepting = true;
    };

    class PluginContext final
    {
    public:
        PluginContext(const PluginContext&) = delete;
        PluginContext& operator=(const PluginContext&) = delete;

        [[nodiscard]] const std::string& PluginId() const noexcept { return m_pluginId; }
        [[nodiscard]] RuntimePluginCapability GrantedCapabilities() const noexcept { return m_granted; }

        [[nodiscard]] Scene::SystemToken RegisterSystem(std::string name, int priority,
            Scene::SystemScheduler::UpdateFunction update)
        {
            if (!HasPluginCapability(m_granted, RuntimePluginCapability::RuntimeSystems) ||
                name.empty() || !update)
                return 0;

            const std::string qualifiedName = m_pluginId + "::" + name;
            const auto token = m_scheduler.RegisterSystem(qualifiedName, priority, std::move(update));
            m_systemTokens.push_back(token);
            return token;
        }

        template<class Event, class Function>
        [[nodiscard]] bool Subscribe(Function&& function)
        {
            if (!HasPluginCapability(m_granted, RuntimePluginCapability::Events) ||
                !m_events || !function)
                return false;

            const auto gate = m_gate;
            const auto token = m_events->Subscribe<Event>(
                [gate, callback = std::function<void(const Event&)>(std::forward<Function>(function))]
                (const Event& event) mutable
                {
                    if (!gate->Enter()) return;
                    struct CallbackGuard
                    {
                        std::shared_ptr<RuntimePluginCallbackGate> gate;
                        ~CallbackGuard() { gate->Leave(); }
                    } guard{gate};
                    callback(event);
                });

            m_cleanup.emplace_back([events = m_events, token]
            {
                (void)events->Unsubscribe<Event>(token);
            });
            return true;
        }

        template<class Event>
        [[nodiscard]] bool Publish(const Event& event) const
        {
            if (!HasPluginCapability(m_granted, RuntimePluginCapability::Events) || !m_events)
                return false;
            m_events->Publish(event);
            return true;
        }

    private:
        friend class RuntimePluginManager;

        PluginContext(std::string pluginId, RuntimePluginCapability granted,
            Scene::SystemScheduler& scheduler, Core::EventBus* events,
            std::vector<Scene::SystemToken>& systemTokens,
            std::vector<std::function<void()>>& cleanup,
            std::shared_ptr<RuntimePluginCallbackGate> gate)
            : m_pluginId(std::move(pluginId)), m_granted(granted), m_scheduler(scheduler),
              m_events(events), m_systemTokens(systemTokens), m_cleanup(cleanup),
              m_gate(std::move(gate)) {}

        std::string m_pluginId;
        RuntimePluginCapability m_granted;
        Scene::SystemScheduler& m_scheduler;
        Core::EventBus* m_events;
        std::vector<Scene::SystemToken>& m_systemTokens;
        std::vector<std::function<void()>>& m_cleanup;
        std::shared_ptr<RuntimePluginCallbackGate> m_gate;
    };

    class IRuntimePlugin
    {
    public:
        virtual ~IRuntimePlugin() = default;
        // The context is valid only for the duration of OnLoad. Retain neither
        // its address nor references to its internals after this call returns.
        virtual bool OnLoad(PluginContext& context, std::string& error) = 0;
        virtual void OnUnload() noexcept = 0;
    };

    struct RuntimePluginDescriptorV1
    {
        std::uint32_t abiVersion = RuntimePluginAbiVersion;
        std::uint32_t engineApiVersion = RuntimePluginEngineApiVersion;
        const char* id = nullptr;
        const char* name = nullptr;
        std::uint32_t versionMajor = 1;
        std::uint32_t versionMinor = 0;
        std::uint32_t versionPatch = 0;
        const char* const* dependencies = nullptr;
        std::size_t dependencyCount = 0;
        std::uint64_t requiredCapabilities = 0;
        IRuntimePlugin* (*create)() = nullptr;
        void (*destroy)(IRuntimePlugin*) noexcept = nullptr;
    };

    using RuntimePluginDescriptorFunction = const RuntimePluginDescriptorV1* (*)() noexcept;
}

#if defined(_WIN32)
#define GPLATFORM_RUNTIME_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define GPLATFORM_RUNTIME_PLUGIN_EXPORT extern "C"
#endif
