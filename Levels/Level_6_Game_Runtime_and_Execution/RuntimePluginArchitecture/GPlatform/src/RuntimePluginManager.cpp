#include "GPlatform/Runtime/RuntimePluginManager.hpp"
#include "GPlatform/Runtime/RuntimeDiagnostics.hpp"

#include <algorithm>
#include <atomic>
#include <array>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <cstring>
#include <exception>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace GPlatform::Runtime
{
    namespace
    {
        struct RuntimePluginEventEnvelope
        {
            std::string name;
            std::vector<std::uint8_t> payload;
        };

        constexpr std::uint64_t KnownCapabilities =
            PluginCapabilityBits(RuntimePluginCapability::RuntimeSystems) |
            PluginCapabilityBits(RuntimePluginCapability::Events) |
            PluginCapabilityBits(RuntimePluginCapability::SceneRead) |
            PluginCapabilityBits(RuntimePluginCapability::SceneWrite);

        [[nodiscard]] bool HasCapability(std::uint64_t granted,
            RuntimePluginCapability required) noexcept
        {
            return (granted & PluginCapabilityBits(required)) ==
                PluginCapabilityBits(required);
        }

        [[nodiscard]] bool IsValidText(const char* value) noexcept
        {
            return value && value[0] != '\0';
        }

        struct PluginFaultState final
        {
            void Fail(const std::string& message) noexcept
            {
                try
                {
                    std::scoped_lock lock(mutex);
                    if (!faulted.exchange(true, std::memory_order_acq_rel))
                        error = message;
                }
                catch (...) { faulted.store(true, std::memory_order_release); }
            }

            [[nodiscard]] std::string Message() const
            {
                std::scoped_lock lock(mutex);
                return error.empty() ? "Plugin callback reported an unspecified failure." : error;
            }

            std::atomic_bool faulted{false};
            mutable std::mutex mutex;
            std::string error;
        };

        struct CallbackGate final
        {
            bool Enter()
            {
                std::scoped_lock lock(mutex);
                if (!accepting) return false;
                ++active;
                return true;
            }

            void Leave() noexcept
            {
                std::scoped_lock lock(mutex);
                if (active > 0) --active;
                if (active == 0) idle.notify_all();
            }

            void StopAndWait() noexcept
            {
                std::unique_lock lock(mutex);
                accepting = false;
                idle.wait(lock, [this] { return active == 0; });
            }

            std::mutex mutex;
            std::condition_variable idle;
            std::size_t active = 0;
            bool accepting = true;
        };

        struct CallbackGuard
        {
            std::shared_ptr<CallbackGate> gate;
            ~CallbackGuard() { gate->Leave(); }
        };

        [[nodiscard]] bool RegisterSystem(void* context, const char* name, int priority,
            RuntimePluginUpdateFunction update, void* userData) noexcept;
        [[nodiscard]] bool SubscribeEvent(void* context, const char* eventName,
            RuntimePluginEventFunction callback, void* userData) noexcept;
        [[nodiscard]] bool PublishEvent(void* context, const char* eventName,
            const void* payload, std::size_t payloadSize) noexcept;
        [[nodiscard]] std::uint64_t CreateEntity(void* context, void* world,
            const char* name) noexcept;
        [[nodiscard]] std::size_t EntityCount(void* context, void* world) noexcept;
    }

    struct RuntimePluginHostState
    {
        std::string pluginId;
        Scene::SystemScheduler* scheduler = nullptr;
        Core::EventBus* events = nullptr;
        std::uint64_t grantedCapabilities = 0;
        std::vector<Scene::SystemToken> systemTokens;
        std::vector<std::function<void()>> cleanup;
        std::shared_ptr<CallbackGate> callbackGate = std::make_shared<CallbackGate>();
        std::shared_ptr<PluginFaultState> faultState = std::make_shared<PluginFaultState>();
        std::atomic_bool faultHandled{false};
        RuntimePluginHostApiV1 api{};
    };

    namespace
    {
        bool RegisterSystem(void* context, const char* name, int priority,
            RuntimePluginUpdateFunction update, void* userData) noexcept
        {
            auto* state = static_cast<RuntimePluginHostState*>(context);
            if (!state || !state->scheduler || !HasCapability(state->grantedCapabilities,
                RuntimePluginCapability::RuntimeSystems) || !IsValidText(name) || !update)
                return false;

            try
            {
                const std::string qualifiedName = state->pluginId + "::" + name;
                const auto gate = state->callbackGate;
                const auto fault = state->faultState;
                const auto token = state->scheduler->RegisterSystem(qualifiedName, priority,
                    [gate, fault, update, userData](Scene::World& world, float deltaSeconds)
                    {
                        if (fault->faulted.load(std::memory_order_acquire) || !gate->Enter()) return;
                        CallbackGuard guard{gate};
                        try
                        {
                            if (!update(userData, &world, deltaSeconds))
                                fault->Fail("Plugin system callback returned failure.");
                        }
                        catch (const std::exception& exception) { fault->Fail(exception.what()); }
                        catch (...) { fault->Fail("Plugin system callback threw an unknown exception."); }
                    });
                try { state->systemTokens.push_back(token); }
                catch (...)
                {
                    (void)state->scheduler->UnregisterSystem(token);
                    return false;
                }
                return true;
            }
            catch (...) { return false; }
        }

        bool SubscribeEvent(void* context, const char* eventName,
            RuntimePluginEventFunction callback, void* userData) noexcept
        {
            auto* state = static_cast<RuntimePluginHostState*>(context);
            if (!state || !state->events || !HasCapability(state->grantedCapabilities,
                RuntimePluginCapability::Events) || !IsValidText(eventName) || !callback)
                return false;

            try
            {
                const std::string subscribedName(eventName);
                const auto gate = state->callbackGate;
                const auto fault = state->faultState;
                const auto token = state->events->SubscribeRoute<RuntimePluginEventEnvelope>(
                    subscribedName, state->pluginId,
                    [gate, fault, subscribedName, callback, userData](const RuntimePluginEventEnvelope& event)
                    {
                        if (fault->faulted.load(std::memory_order_acquire) || !gate->Enter()) return;
                        CallbackGuard guard{gate};
                        try
                        {
                            if (!callback(userData, event.name.c_str(),
                                event.payload.empty() ? nullptr : event.payload.data(), event.payload.size()))
                                fault->Fail("Plugin event callback returned failure: " + subscribedName);
                        }
                        catch (const std::exception& exception) { fault->Fail(exception.what()); }
                        catch (...) { fault->Fail("Plugin event callback threw an unknown exception."); }
                    });
                try
                {
                    state->cleanup.emplace_back([events = state->events, token]
                    {
                        (void)events->UnsubscribeRoute<RuntimePluginEventEnvelope>(token);
                    });
                }
                catch (...)
                {
                    (void)state->events->UnsubscribeRoute<RuntimePluginEventEnvelope>(token);
                    return false;
                }
                return true;
            }
            catch (...) { return false; }
        }

        bool PublishEvent(void* context, const char* eventName,
            const void* payload, std::size_t payloadSize) noexcept
        {
            auto* state = static_cast<RuntimePluginHostState*>(context);
            if (!state || !state->events || !HasCapability(state->grantedCapabilities,
                RuntimePluginCapability::Events) || !IsValidText(eventName) ||
                (payloadSize != 0 && !payload) || payloadSize > 16U * 1024U * 1024U)
                return false;

            try
            {
                RuntimePluginEventEnvelope event;
                event.name = eventName;
                if (payloadSize != 0)
                {
                    const auto* bytes = static_cast<const std::uint8_t*>(payload);
                    event.payload.assign(bytes, bytes + payloadSize);
                }
                (void)state->events->PublishRouted(event.name, event);
                return true;
            }
            catch (...) { return false; }
        }

        std::uint64_t CreateEntity(void* context, void* world, const char* name) noexcept
        {
            const auto* state = static_cast<const RuntimePluginHostState*>(context);
            if (!state || !world || !IsValidText(name) ||
                !HasCapability(state->grantedCapabilities, RuntimePluginCapability::SceneWrite))
                return 0;
            try
            {
                return static_cast<Scene::World*>(world)->CreateEntity(name);
            }
            catch (...) { return 0; }
        }

        std::size_t EntityCount(void* context, void* world) noexcept
        {
            const auto* state = static_cast<const RuntimePluginHostState*>(context);
            if (!state || !world ||
                !HasCapability(state->grantedCapabilities, RuntimePluginCapability::SceneRead))
                return 0;
            return static_cast<const Scene::World*>(world)->EntityCount();
        }
    }

    RuntimePluginManager::RuntimePluginManager(Scene::SystemScheduler& scheduler,
        Core::EventBus* events, RuntimePluginCapability allowedCapabilities,
        SafePointPredicate safePoint)
        : m_scheduler(scheduler), m_events(events),
          m_allowedCapabilities(allowedCapabilities), m_safePoint(std::move(safePoint))
    {
    }

    RuntimePluginManager::~RuntimePluginManager()
    {
        std::string ignored;
        if (!UnloadAll(&ignored))
            std::terminate(); // Never release a DLL while callbacks can still target its code.
    }

    bool RuntimePluginManager::SetError(const std::string& message, std::string* error) const
    {
        if (error) *error = message;
        return false;
    }

    bool RuntimePluginManager::IsAtSafePoint() const noexcept
    {
        if (m_scheduler.IsUpdating()) return false;
        if (!m_safePoint) return true;
        try { return m_safePoint(); } catch (...) { return false; }
    }

    bool RuntimePluginManager::SetEventBus(Core::EventBus* events) noexcept
    {
        if (!IsAtSafePoint()) return false;
        for (const auto& plugin : m_plugins)
        {
            if (HasCapability(PluginCapabilityBits(plugin.info.capabilities),
                RuntimePluginCapability::Events) && plugin.hostState &&
                plugin.hostState->events != events)
                return false;
        }
        m_events = events;
        for (auto& plugin : m_plugins)
            if (plugin.hostState) plugin.hostState->events = events;
        return true;
    }

    bool RuntimePluginManager::Load(const std::filesystem::path& libraryPath, std::string* error)
    {
        if (!IsAtSafePoint())
            return SetError("Plugins can only be loaded at a runtime safe point.", error);

#if !defined(_WIN32)
        (void)libraryPath;
        return SetError("Native runtime plugins currently require the Windows host.", error);
#else
        std::error_code filesystemError;
        const auto absolutePath = std::filesystem::absolute(libraryPath, filesystemError);
        if (filesystemError || !std::filesystem::is_regular_file(absolutePath, filesystemError) ||
            filesystemError)
            return SetError("Plugin library path does not identify a readable file.", error);

        HMODULE module = LoadLibraryExW(absolutePath.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module)
            return SetError("Windows could not load the plugin DLL (error " +
                std::to_string(GetLastError()) + ").", error);

        const auto releaseModule = [&module]
        {
            if (module) { (void)FreeLibrary(module); module = nullptr; }
        };

        const auto descriptorFunction = reinterpret_cast<RuntimePluginDescriptorFunction>(
            GetProcAddress(module, "GPlatformGetRuntimePluginV1"));
        if (!descriptorFunction)
        {
            releaseModule();
            return SetError("Plugin does not export GPlatformGetRuntimePluginV1.", error);
        }

        const RuntimePluginDescriptorV1* descriptor = descriptorFunction();
        if (!descriptor || descriptor->abiVersion != RuntimePluginAbiVersion ||
            descriptor->engineApiVersion != RuntimePluginEngineApiVersion ||
            !IsValidText(descriptor->id) || !IsValidText(descriptor->name) ||
            !descriptor->create || !descriptor->destroy || !descriptor->onLoad ||
            !descriptor->onUnload || descriptor->dependencyCount > 128 ||
            (descriptor->dependencyCount != 0 && !descriptor->dependencies))
        {
            releaseModule();
            return SetError("Plugin descriptor is invalid or incompatible with this runtime API.", error);
        }

        if (std::any_of(m_plugins.begin(), m_plugins.end(), [&](const LoadedPlugin& item)
            { return item.info.id == descriptor->id; }))
        {
            releaseModule();
            return SetError("A plugin with this identifier is already loaded.", error);
        }

        const auto required = descriptor->requiredCapabilities;
        if ((required & ~KnownCapabilities) != 0 ||
            (required & ~PluginCapabilityBits(m_allowedCapabilities)) != 0)
        {
            releaseModule();
            return SetError("Plugin requests capabilities that this host has not granted.", error);
        }
        if ((required & PluginCapabilityBits(RuntimePluginCapability::Events)) != 0 && !m_events)
        {
            releaseModule();
            return SetError("Plugin requires event access, but this runtime has no EventBus.", error);
        }

        std::vector<std::string> dependencies;
        try
        {
            dependencies.reserve(descriptor->dependencyCount);
            for (std::size_t i = 0; i < descriptor->dependencyCount; ++i)
            {
                const char* dependency = descriptor->dependencies[i];
                if (!IsValidText(dependency) ||
                    std::find(dependencies.begin(), dependencies.end(), dependency) != dependencies.end())
                {
                    releaseModule();
                    return SetError("Plugin dependency list contains an empty or duplicate identifier.", error);
                }
                const bool loaded = std::any_of(m_plugins.begin(), m_plugins.end(),
                    [&](const LoadedPlugin& item) { return item.info.id == dependency; });
                if (!loaded)
                {
                    releaseModule();
                    return SetError("Required plugin dependency is not loaded: " +
                        std::string(dependency), error);
                }
                dependencies.emplace_back(dependency);
            }
        }
        catch (...)
        {
            releaseModule();
            return SetError("The runtime could not validate the plugin dependency list.", error);
        }

        void* instance = descriptor->create();
        if (!instance)
        {
            releaseModule();
            return SetError("Plugin factory returned a null instance.", error);
        }

        try { m_plugins.reserve(m_plugins.size() + 1); }
        catch (...)
        {
            descriptor->destroy(instance);
            releaseModule();
            return SetError("The runtime could not reserve a plugin registry slot.", error);
        }

        LoadedPlugin candidate;
        try
        {
            candidate.info.id = descriptor->id;
            candidate.info.name = descriptor->name;
            candidate.info.versionMajor = descriptor->versionMajor;
            candidate.info.versionMinor = descriptor->versionMinor;
            candidate.info.versionPatch = descriptor->versionPatch;
            candidate.info.libraryPath = absolutePath;
            candidate.info.capabilities = static_cast<RuntimePluginCapability>(required);
            candidate.module = module;
            candidate.instance = instance;
            candidate.destroy = descriptor->destroy;
            candidate.onUnload = descriptor->onUnload;
            candidate.dependencies = std::move(dependencies);
            candidate.hostState = std::make_shared<RuntimePluginHostState>();
            candidate.hostState->pluginId = candidate.info.id;
            candidate.hostState->scheduler = &m_scheduler;
            candidate.hostState->events = m_events;
            candidate.hostState->grantedCapabilities = required;
            candidate.hostState->api = RuntimePluginHostApiV1{
                RuntimePluginAbiVersion, required, candidate.hostState.get(),
                &RegisterSystem, &SubscribeEvent, &PublishEvent, &CreateEntity, &EntityCount
            };
        }
        catch (...)
        {
            if (candidate.hostState) Cleanup(candidate);
            descriptor->destroy(instance);
            releaseModule();
            return SetError("The runtime could not allocate plugin lifecycle state.", error);
        }

        std::array<char, 512> errorBuffer{};
        const bool initialized = descriptor->onLoad(instance, &candidate.hostState->api,
            errorBuffer.data(), errorBuffer.size());
        if (!initialized)
        {
            Cleanup(candidate);
            candidate.destroy(candidate.instance);
            candidate.instance = nullptr;
            releaseModule();
            const std::string detail = errorBuffer[0] == '\0'
                ? "Plugin initialization was rejected." : std::string(errorBuffer.data());
            return SetError("Plugin '" + candidate.info.id + "' failed to initialize: " + detail, error);
        }

        m_plugins.push_back(std::move(candidate));
        module = nullptr;

        if (error) error->clear();
        return true;
#endif
    }

    void RuntimePluginManager::Cleanup(LoadedPlugin& plugin) noexcept
    {
        if (!plugin.hostState) return;
        auto& state = *plugin.hostState;
        if (state.callbackGate) state.callbackGate->StopAndWait();

        for (auto it = state.cleanup.rbegin(); it != state.cleanup.rend(); ++it)
        {
            try { (*it)(); } catch (...) {}
        }
        state.cleanup.clear();

        for (auto it = state.systemTokens.rbegin(); it != state.systemTokens.rend(); ++it)
        {
            try { (void)m_scheduler.UnregisterSystem(*it); } catch (...) {}
        }
        state.systemTokens.clear();
    }

    bool RuntimePluginManager::Unload(const std::string& pluginId, std::string* error)
    {
        if (!IsAtSafePoint())
            return SetError("Plugins can only be unloaded at a runtime safe point.", error);

        const auto found = std::find_if(m_plugins.begin(), m_plugins.end(),
            [&](const LoadedPlugin& item) { return item.info.id == pluginId; });
        if (found == m_plugins.end())
            return SetError("Plugin is not loaded: " + pluginId, error);

        const bool hasDependents = std::any_of(m_plugins.begin(), m_plugins.end(),
            [&](const LoadedPlugin& item)
            {
                return item.info.id != pluginId &&
                    std::find(item.dependencies.begin(), item.dependencies.end(), pluginId) != item.dependencies.end();
            });
        if (hasDependents)
            return SetError("Cannot unload a plugin while another loaded plugin depends on it.", error);

        Cleanup(*found);
        if (found->instance)
        {
            found->onUnload(found->instance);
            found->destroy(found->instance);
            found->instance = nullptr;
        }

#if defined(_WIN32)
        if (found->module) (void)FreeLibrary(static_cast<HMODULE>(found->module));
#endif
        m_plugins.erase(found);
        if (error) error->clear();
        return true;
    }


    bool RuntimePluginManager::Reload(const std::string& pluginId,
        const std::filesystem::path& replacementLibrary, std::string* error)
    {
        if (!IsAtSafePoint())
            return SetError("Plugins can only be reloaded at a runtime safe point.", error);

        const auto found = std::find_if(m_plugins.begin(), m_plugins.end(),
            [&](const LoadedPlugin& item) { return item.info.id == pluginId; });
        if (found == m_plugins.end())
            return SetError("Plugin is not loaded: " + pluginId, error);

        const auto previousLibrary = found->info.libraryPath;
        std::vector<std::string> previouslyLoaded;
        previouslyLoaded.reserve(m_plugins.size());
        for (const auto& item : m_plugins) previouslyLoaded.push_back(item.info.id);

        if (!Unload(pluginId, error)) return false;

        std::string replacementError;
        if (Load(replacementLibrary, &replacementError))
        {
            if (IsLoaded(pluginId))
            {
                if (error) error->clear();
                return true;
            }

            // A replacement must keep the stable plugin identifier so existing
            // dependency declarations continue to refer to the same contract.
            const auto current = LoadedPlugins();
            for (const auto& item : current)
            {
                if (std::find(previouslyLoaded.begin(), previouslyLoaded.end(), item.id) ==
                    previouslyLoaded.end())
                    (void)Unload(item.id, nullptr);
            }
            replacementError = "Replacement library declared a different plugin identifier.";
        }

        std::string restoreError;
        if (Load(previousLibrary, &restoreError))
            return SetError("Plugin reload failed; the previous version was restored. " +
                replacementError, error);

        return SetError("Plugin reload failed and the previous version could not be restored. " +
            replacementError + " Restore error: " + restoreError, error);
    }

    bool RuntimePluginManager::UnloadAll(std::string* error)
    {
        if (!IsAtSafePoint())
            return SetError("Plugins can only be unloaded at a runtime safe point.", error);

        while (!m_plugins.empty())
        {
            const std::string id = m_plugins.back().info.id;
            if (!Unload(id, error)) return false;
        }
        if (error) error->clear();
        return true;
    }


    std::size_t RuntimePluginManager::ProcessPendingFaults(
        RuntimeDiagnostics& diagnostics, std::uint64_t frameIndex)
    {
        if (!IsAtSafePoint()) return 0;

        std::size_t disabledPlugins = 0;
        for (auto& plugin : m_plugins)
        {
            if (!plugin.hostState || !plugin.hostState->faultState ||
                !plugin.hostState->faultState->faulted.load(std::memory_order_acquire) ||
                plugin.hostState->faultHandled.exchange(true, std::memory_order_acq_rel))
                continue;

            for (const auto token : plugin.hostState->systemTokens)
                (void)m_scheduler.SetEnabled(token, false);

            try
            {
                const std::string detail = plugin.hostState->faultState->Message();
                diagnostics.RecordSystemHealth("Plugin:" + plugin.info.id, false, detail, frameIndex);
            }
            catch (...) {}
            ++disabledPlugins;
        }
        return disabledPlugins;
    }

    bool RuntimePluginManager::PublishEvent(const std::string& eventName,
        const void* payload, std::size_t payloadSize) const noexcept
    {
        if (!m_events || eventName.empty() || (payloadSize != 0 && !payload) ||
            payloadSize > 16U * 1024U * 1024U)
            return false;
        try
        {
            RuntimePluginEventEnvelope event;
            event.name = eventName;
            if (payloadSize != 0)
            {
                const auto* bytes = static_cast<const std::uint8_t*>(payload);
                event.payload.assign(bytes, bytes + payloadSize);
            }
            m_events->Publish(event);
            return true;
        }
        catch (...) { return false; }
    }

    bool RuntimePluginManager::IsLoaded(const std::string& pluginId) const noexcept
    {
        return std::any_of(m_plugins.begin(), m_plugins.end(),
            [&](const LoadedPlugin& item) { return item.info.id == pluginId; });
    }

    std::vector<RuntimePluginInfo> RuntimePluginManager::LoadedPlugins() const
    {
        std::vector<RuntimePluginInfo> result;
        result.reserve(m_plugins.size());
        for (const auto& plugin : m_plugins)
        {
            RuntimePluginInfo info = plugin.info;
            info.dependencies = plugin.dependencies;
            if (plugin.hostState && plugin.hostState->faultState)
            {
                info.healthy = !plugin.hostState->faultState->faulted.load(std::memory_order_acquire);
                if (!info.healthy) info.lastError = plugin.hostState->faultState->Message();
            }
            result.push_back(std::move(info));
        }
        return result;
    }
}
