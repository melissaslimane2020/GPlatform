#pragma once

#include "GPlatform/Runtime/RuntimePlugin.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace GPlatform::Runtime
{
    struct RuntimePluginInfo
    {
        std::string id;
        std::string name;
        std::uint32_t versionMajor = 0;
        std::uint32_t versionMinor = 0;
        std::uint32_t versionPatch = 0;
        std::filesystem::path libraryPath;
        RuntimePluginCapability capabilities = RuntimePluginCapability::None;
    };

    // Loads native plugin DLLs on Windows. Load/unload must occur at a runtime
    // safe point (never from inside SystemScheduler::Update). A plugin may only
    // be unloaded after every plugin depending on it has been unloaded.
    class RuntimePluginManager final
    {
    public:
        explicit RuntimePluginManager(Scene::SystemScheduler& scheduler,
            Core::EventBus* events = nullptr,
            RuntimePluginCapability allowedCapabilities =
                RuntimePluginCapability::RuntimeSystems | RuntimePluginCapability::Events);
        ~RuntimePluginManager();

        RuntimePluginManager(const RuntimePluginManager&) = delete;
        RuntimePluginManager& operator=(const RuntimePluginManager&) = delete;

        // The event source may change only while no plugins are loaded.
        [[nodiscard]] bool SetEventBus(Core::EventBus* events) noexcept;

        [[nodiscard]] bool Load(const std::filesystem::path& libraryPath,
            std::string* error = nullptr);
        [[nodiscard]] bool Unload(const std::string& pluginId,
            std::string* error = nullptr);
        [[nodiscard]] bool UnloadAll(std::string* error = nullptr);

        [[nodiscard]] bool IsLoaded(const std::string& pluginId) const noexcept;
        [[nodiscard]] std::size_t LoadedCount() const noexcept { return m_plugins.size(); }
        [[nodiscard]] std::vector<RuntimePluginInfo> LoadedPlugins() const;

    private:
        struct LoadedPlugin
        {
            RuntimePluginInfo info;
            void* module = nullptr;
            IRuntimePlugin* instance = nullptr;
            void (*destroy)(IRuntimePlugin*) noexcept = nullptr;
            std::vector<Scene::SystemToken> systemTokens;
            std::vector<std::function<void()>> cleanup;
            std::shared_ptr<RuntimePluginCallbackGate> callbackGate;
            std::vector<std::string> dependencies;
        };

        void Cleanup(LoadedPlugin& plugin) noexcept;
        [[nodiscard]] bool SetError(const std::string& message, std::string* error) const;

        Scene::SystemScheduler& m_scheduler;
        Core::EventBus* m_events;
        RuntimePluginCapability m_allowedCapabilities;
        std::vector<LoadedPlugin> m_plugins;
    };
}
