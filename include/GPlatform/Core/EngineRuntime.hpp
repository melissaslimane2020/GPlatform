#pragma once

#include "GPlatform/Core/Configuration.hpp"
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/RuntimeEventOrchestrator.hpp"
#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Core/JobGroup.hpp"
#include "GPlatform/Core/JobSynchronization.hpp"
#include "GPlatform/Core/Memory.hpp"
#include "GPlatform/Core/ResourceManager.hpp"
#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"
#include "GPlatform/Core/RuntimeFaultRecovery.hpp"
#include "GPlatform/Core/SubsystemDependencyGraph.hpp"

#include <atomic>
#include <filesystem>
#include <memory>
#include <vector>
#include <string>

namespace GPlatform::Core
{
    struct EngineInitializedEvent {};
    struct EngineShutdownEvent {};

    class EngineRuntime final
    {
    public:
        EngineRuntime();
        ~EngineRuntime();
        EngineRuntime(const EngineRuntime&) = delete;
        EngineRuntime& operator=(const EngineRuntime&) = delete;

        [[nodiscard]] bool Initialize(const std::filesystem::path& configPath = {},
                                      std::size_t workerCount = 0,
                                      const std::vector<std::string>& commandLineOverrides = {});
        // A worker may request shutdown without joining itself. The engine-owning thread
        // observes this flag and performs the actual ordered teardown by calling Shutdown().
        void Shutdown() noexcept;
        [[nodiscard]] bool ShutdownRequested() const noexcept
        { return m_shutdownRequested.load(std::memory_order_acquire); }
        void BeginFrame() noexcept { if (m_frameArena) m_frameArena->Reset(); }
        void SaveConfiguration() const noexcept;
        [[nodiscard]] bool IsInitialized() const noexcept { return m_initialized; }
        [[nodiscard]] bool IsSafeMode() const noexcept { return m_faultRecovery.IsSafeMode(); }
        [[nodiscard]] RuntimeLifecycleState LifecycleState() const noexcept { return m_lifecycleState.load(std::memory_order_acquire); }

        JobSystem& Jobs() noexcept { return m_jobs; }
        [[nodiscard]] JobGroup CreateJobGroup() { return JobGroup(m_jobs); }
        RuntimeTaskCoordinator& Tasks() noexcept { return m_tasks; }
        RuntimeFaultRecovery& Faults() noexcept { return m_faultRecovery; }
        EventBus& Events() noexcept { return m_events; }
        RuntimeEventOrchestrator& RuntimeEvents() noexcept { return m_runtimeEvents; }
        ResourceManager& Resources() noexcept { return m_resources; }
        Configuration& Config() noexcept { return m_config; }
        LinearArena& FrameMemory() noexcept { return *m_frameArena; }

    private:
        void PublishRuntimeEvent(RuntimeEventKind kind, RuntimeLifecycleState state,
                                 std::string subsystem = {}, std::string message = {}) noexcept;

        SubsystemDependencyGraph m_subsystems;
        JobSystem m_jobs;
        RuntimeTaskCoordinator m_tasks;
        RuntimeFaultRecovery m_faultRecovery;
        EventBus m_events;
        RuntimeEventOrchestrator m_runtimeEvents;
        ResourceManager m_resources;
        Configuration m_config;
        Configuration m_userConfig;
        std::unique_ptr<LinearArena> m_frameArena;
        std::filesystem::path m_configPath;
        std::atomic<RuntimeLifecycleState> m_lifecycleState{RuntimeLifecycleState::Cold};
        std::atomic<bool> m_shutdownRequested{false};
        bool m_initialized = false;
    };
}
