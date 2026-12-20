#pragma once

#include "GPlatform/Runtime/RuntimePlugin.hpp"
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Scene/SystemScheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace GPlatform::Runtime
{
    class RuntimeDiagnostics;
    struct RuntimePluginHostState;

    struct RuntimePluginInfo
    {
        std::string id;
        std::string name;
        std::uint32_t versionMajor = 0;
        std::uint32_t versionMinor = 0;
        std::uint32_t versionPatch = 0;
        std::filesystem::path libraryPath;
        RuntimePluginCapability capabilities = RuntimePluginCapability::None;
        bool healthy = true;
        std::string lastError;
        std::vector<std::string> dependencies;
    };

    // Native DLLs execute in-process. The public plugin boundary is C-compatible;
    // the host owns all C++ objects and keeps DLL callbacks alive only while loaded.
    // Load/unload must occur at a runtime safe point, never inside a system update.
    class RuntimePluginManager final
    {
    public:
        using SafePointPredicate = std::function<bool()>;

        explicit RuntimePluginManager(Scene::SystemScheduler& scheduler,
            Core::EventBus* events = nullptr,
            RuntimePluginCapability allowedCapabilities =
                RuntimePluginCapability::RuntimeSystems | RuntimePluginCapability::Events |
                RuntimePluginCapability::SceneRead | RuntimePluginCapability::SceneWrite,
            SafePointPredicate safePoint = {});
        ~RuntimePluginManager();

        RuntimePluginManager(const RuntimePluginManager&) = delete;
        RuntimePluginManager& operator=(const RuntimePluginManager&) = delete;

        [[nodiscard]] bool SetEventBus(Core::EventBus* events) noexcept;
        [[nodiscard]] bool Load(const std::filesystem::path& libraryPath,
            std::string* error = nullptr);
        [[nodiscard]] bool Unload(const std::string& pluginId,
            std::string* error = nullptr);
        // Replaces a plugin at a safe point. If the replacement fails, the prior
        // library is loaded again; plugin-owned in-memory state is not preserved.
        [[nodiscard]] bool Reload(const std::string& pluginId,
            const std::filesystem::path& replacementLibrary,
            std::string* error = nullptr);
        [[nodiscard]] bool UnloadAll(std::string* error = nullptr);
        [[nodiscard]] std::size_t ProcessPendingFaults(RuntimeDiagnostics& diagnostics,
            std::uint64_t frameIndex);
        [[nodiscard]] bool PublishEvent(const std::string& eventName,
            const void* payload = nullptr, std::size_t payloadSize = 0) const noexcept;

        [[nodiscard]] bool IsLoaded(const std::string& pluginId) const noexcept;
        [[nodiscard]] std::size_t LoadedCount() const noexcept { return m_plugins.size(); }
        [[nodiscard]] std::vector<RuntimePluginInfo> LoadedPlugins() const;

    private:
        struct LoadedPlugin
        {
            RuntimePluginInfo info;
            void* module = nullptr;
            void* instance = nullptr;
            void (*destroy)(void*) noexcept = nullptr;
            void (*onUnload)(void*) noexcept = nullptr;
            std::shared_ptr<RuntimePluginHostState> hostState;
            std::vector<std::string> dependencies;
        };

        void Cleanup(LoadedPlugin& plugin) noexcept;
        [[nodiscard]] bool IsAtSafePoint() const noexcept;
        [[nodiscard]] bool SetError(const std::string& message, std::string* error) const;

        Scene::SystemScheduler& m_scheduler;
        Core::EventBus* m_events;
        RuntimePluginCapability m_allowedCapabilities;
        SafePointPredicate m_safePoint;
        std::vector<LoadedPlugin> m_plugins;
    };
}
