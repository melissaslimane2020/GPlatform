#include "GPlatform/Runtime/RuntimePluginManager.hpp"

#include <algorithm>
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
        constexpr std::uint64_t KnownCapabilities =
            static_cast<std::uint64_t>(RuntimePluginCapability::RuntimeSystems) |
            static_cast<std::uint64_t>(RuntimePluginCapability::Events);

        [[nodiscard]] bool IsValidText(const char* value) noexcept
        {
            return value && value[0] != '\0';
        }

        [[nodiscard]] std::string VersionText(const RuntimePluginDescriptorV1& descriptor)
        {
            return std::to_string(descriptor.versionMajor) + "." +
                std::to_string(descriptor.versionMinor) + "." +
                std::to_string(descriptor.versionPatch);
        }
    }

    RuntimePluginManager::RuntimePluginManager(Scene::SystemScheduler& scheduler,
        Core::EventBus* events, RuntimePluginCapability allowedCapabilities)
        : m_scheduler(scheduler), m_events(events),
          m_allowedCapabilities(allowedCapabilities)
    {
    }

    RuntimePluginManager::~RuntimePluginManager()
    {
        std::string ignored;
        if (!UnloadAll(&ignored))
            std::terminate(); // Never release a module while callbacks can still target it.
    }

    bool RuntimePluginManager::SetError(const std::string& message, std::string* error) const
    {
        if (error) *error = message;
        return false;
    }

    bool RuntimePluginManager::Load(const std::filesystem::path& libraryPath, std::string* error)
    {
        if (m_scheduler.IsUpdating())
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

        const RuntimePluginDescriptorV1* descriptor = nullptr;
        try { descriptor = descriptorFunction(); }
        catch (...)
        {
            releaseModule();
            return SetError("Plugin descriptor function threw an exception.", error);
        }

        if (!descriptor || descriptor->abiVersion != RuntimePluginAbiVersion ||
            descriptor->engineApiVersion != RuntimePluginEngineApiVersion ||
            !IsValidText(descriptor->id) || !IsValidText(descriptor->name) ||
            !descriptor->create || !descriptor->destroy ||
            descriptor->dependencyCount > 128 ||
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
            (required & ~static_cast<std::uint64_t>(m_allowedCapabilities)) != 0)
        {
            releaseModule();
            return SetError("Plugin requests capabilities that this host has not granted.", error);
        }
        const auto granted = static_cast<RuntimePluginCapability>(required);
        if (HasPluginCapability(granted, RuntimePluginCapability::Events) && !m_events)
        {
            releaseModule();
            return SetError("Plugin requires event access, but this runtime has no EventBus.", error);
        }

        std::vector<std::string> dependencies;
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

        IRuntimePlugin* instance = nullptr;
        try { instance = descriptor->create(); }
        catch (...)
        {
            releaseModule();
            return SetError("Plugin factory threw an exception.", error);
        }
        if (!instance)
        {
            releaseModule();
            return SetError("Plugin factory returned a null instance.", error);
        }

        LoadedPlugin candidate;
        candidate.info.id = descriptor->id;
        candidate.info.name = descriptor->name;
        candidate.info.versionMajor = descriptor->versionMajor;
        candidate.info.versionMinor = descriptor->versionMinor;
        candidate.info.versionPatch = descriptor->versionPatch;
        candidate.info.libraryPath = absolutePath;
        candidate.info.capabilities = granted;
        candidate.module = module;
        candidate.instance = instance;
        candidate.destroy = descriptor->destroy;
        candidate.dependencies = std::move(dependencies);
        candidate.callbackGate = std::make_shared<RuntimePluginCallbackGate>();

        PluginContext context(candidate.info.id, granted, m_scheduler, m_events,
            candidate.systemTokens, candidate.cleanup, candidate.callbackGate);
        bool initialized = false;
        std::string pluginError;
        try { initialized = instance->OnLoad(context, pluginError); }
        catch (const std::exception& exception) { pluginError = exception.what(); }
        catch (...) { pluginError = "Plugin OnLoad threw an unknown exception."; }

        if (!initialized)
        {
            Cleanup(candidate);
            if (candidate.instance) candidate.destroy(candidate.instance);
            candidate.instance = nullptr;
            releaseModule();
            const std::string detail = pluginError.empty() ? "Plugin initialization was rejected." : pluginError;
            return SetError("Plugin '" + candidate.info.id + "' failed to initialize: " + detail, error);
        }

        module = nullptr; // Ownership moves into the loaded record.
        m_plugins.push_back(std::move(candidate));
        if (error) error->clear();
        return true;
#endif
    }

    void RuntimePluginManager::Cleanup(LoadedPlugin& plugin) noexcept
    {
        if (plugin.callbackGate) plugin.callbackGate->StopAndWait();

        for (auto it = plugin.cleanup.rbegin(); it != plugin.cleanup.rend(); ++it)
        {
            try { (*it)(); } catch (...) {}
        }
        plugin.cleanup.clear();

        for (auto it = plugin.systemTokens.rbegin(); it != plugin.systemTokens.rend(); ++it)
        {
            try { (void)m_scheduler.UnregisterSystem(*it); } catch (...) {}
        }
        plugin.systemTokens.clear();
    }

    bool RuntimePluginManager::Unload(const std::string& pluginId, std::string* error)
    {
        if (m_scheduler.IsUpdating())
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
            found->instance->OnUnload();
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

    bool RuntimePluginManager::UnloadAll(std::string* error)
    {
        if (m_scheduler.IsUpdating())
            return SetError("Plugins can only be unloaded at a runtime safe point.", error);

        while (!m_plugins.empty())
        {
            const std::string id = m_plugins.back().info.id;
            if (!Unload(id, error)) return false;
        }
        if (error) error->clear();
        return true;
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
        for (const auto& plugin : m_plugins) result.push_back(plugin.info);
        return result;
    }
}
