#include "GPlatform/Core/EngineRuntime.hpp"
#include "GPlatform/Core/Logger.hpp"
#include "GPlatform/Core/ConfigurationProfiles.hpp"
#include "GPlatform/Core/ConfigurationLayerStack.hpp"
#include "GPlatform/Core/ConfigurationSecurity.hpp"
#include "GPlatform/Core/AtomicConfigurationStore.hpp"

#include <algorithm>
#include <system_error>
#include <cstdlib>
#include <string>
#include <functional>

namespace GPlatform::Core
{
    namespace
    {
        struct ScopeExit final
        {
            std::function<void()> action;
            ~ScopeExit() { if (action) action(); }
        };
    }

    void EngineRuntime::PublishRuntimeEvent(RuntimeEventKind kind, RuntimeLifecycleState state,
        std::string subsystem, std::string message) noexcept
    {
        try
        {
            const auto previous = m_lifecycleState.exchange(state, std::memory_order_acq_rel);
            if (previous != state)
            {
                RuntimeEvent changed;
                changed.kind = RuntimeEventKind::StateChanged;
                changed.previousState = previous;
                changed.state = state;
                changed.subsystem = subsystem;
                changed.message = message;
                (void)m_runtimeEvents.Publish(std::move(changed));
            }

            RuntimeEvent event;
            event.kind = kind;
            event.previousState = previous;
            event.state = state;
            event.subsystem = std::move(subsystem);
            event.message = std::move(message);
            (void)m_runtimeEvents.Publish(std::move(event));
        }
        catch (...) {}
    }
    EngineRuntime::EngineRuntime()
        : m_faultRecovery((std::filesystem::current_path() / "Logs" / "runtime-faults.log").string()),
          m_resources(&m_events)
    {
        m_runtimeEvents.SetObserverFailureHandler(
            [](const RuntimeEvent&, const std::string&)
            {
                Logger::Write(LogLevel::Error,
                    L"Runtime event observer failed; dispatch continued for remaining observers.");
            });
    }
    EngineRuntime::~EngineRuntime() { Shutdown(); }

    bool EngineRuntime::Initialize(const std::filesystem::path& configPath,
                                   const std::size_t workerCount,
                                   const std::vector<std::string>& commandLineOverrides)
    {
        if (m_initialized) return true;
        m_shutdownRequested.store(false, std::memory_order_release);
        PublishRuntimeEvent(RuntimeEventKind::StartupBeginning, RuntimeLifecycleState::Starting, "engine");
        ScopeExit startupFailure{[this]()
        {
            if (!m_initialized)
                PublishRuntimeEvent(RuntimeEventKind::SystemError, RuntimeLifecycleState::Faulted,
                    "engine", "Engine initialization failed before reaching the running state.");
        }};
        (void)Logger::Initialize();
        m_configPath = configPath;

        m_config.Set("renderer.vsync", "true");
        m_config.Set("editor.auto_save", "false");
        m_config.Set("editor.auto_save_interval_seconds", "120");
        m_config.Set("jobs.worker_count", "0");
        m_config.Set("memory.frame_arena_bytes", "1048576");

        const char* requestedProfile = std::getenv("GPLATFORM_PROFILE");
        ConfigurationProfile activeProfile = ConfigurationProfile::Editor;
        if (requestedProfile && *requestedProfile &&
            !ConfigurationProfileManager::Parse(requestedProfile, activeProfile))
        {
            Logger::Write(LogLevel::Error, L"GPLATFORM_PROFILE names an unknown configuration profile.");
            Logger::Shutdown();
            return false;
        }

        std::vector<ConfigurationValidationIssue> layerIssues;
        if (!ConfigurationProfileManager::Load(activeProfile,
            std::filesystem::current_path() / "Config" / "Profiles", m_config, &layerIssues))
        {
            Logger::Write(LogLevel::Error, L"Selected configuration profile could not be loaded.");
            Logger::Shutdown();
            return false;
        }

        // Migrate every persisted mutable layer before parsing/loading it. A failed
        // migration aborts initialization without applying a partially upgraded layer.
        const auto migrateIfPresent = [&](const std::filesystem::path& path, const wchar_t* layerName) {
            if (path.empty()) return true;
            std::error_code error;
            const bool exists = std::filesystem::exists(path, error);
            if (error) {
                Logger::Write(LogLevel::Error, L"Configuration path could not be inspected.");
                return false;
            }
            if (!exists) return true;

            ConfigurationMigrationManager migrations;
            ConfigurationMigrationReport report;
            if (!migrations.Migrate(path, ConfigurationMigrationManager::CurrentVersion,
                report, &layerIssues, m_config.GetSchema()))
            {
                Logger::Write(LogLevel::Error, L"Configuration migration failed; the original file was preserved.");
                return false;
            }
            std::string securityError;
            if (!ConfigurationSecurity::ApplyPrivateFilePermissions(path, &securityError))
            {
                Logger::Write(LogLevel::Error, L"Configuration file permissions could not be restricted; initialization was stopped.");
                return false;
            }
            const auto backupPath = AtomicConfigurationStore::BackupPath(path);
            std::error_code backupError;
            if (std::filesystem::exists(backupPath, backupError) &&
                !ConfigurationSecurity::ApplyPrivateFilePermissions(backupPath, &securityError))
            {
                Logger::Write(LogLevel::Error, L"Configuration backup permissions could not be restricted; initialization was stopped.");
                return false;
            }
            if (backupError)
            {
                Logger::Write(LogLevel::Error, L"Configuration backup path could not be inspected.");
                return false;
            }

            if (!report.appliedMigrations.empty())
                Logger::Write(LogLevel::Info, layerName);
            return true;
        };

        const auto projectPath = std::filesystem::current_path() / "Project.cfg";
        if (!migrateIfPresent(projectPath, L"Project configuration migrated with a pre-migration backup.") ||
            !migrateIfPresent(m_configPath, L"User configuration migrated with a pre-migration backup."))
        {
            Logger::Shutdown();
            return false;
        }

        m_userConfig = Configuration{};
        if (!m_userConfig.AttachSchema(m_config.GetSchema(), true, &layerIssues))
        {
            Logger::Write(LogLevel::Error, L"User configuration schema could not be initialized.");
            Logger::Shutdown();
            return false;
        }

        if (!m_configPath.empty())
        {
            std::error_code error;
            const bool userExists = std::filesystem::exists(m_configPath, error);
            if (error || (userExists && !m_userConfig.Load(m_configPath, &layerIssues)))
            {
                Logger::Write(LogLevel::Error, L"User configuration layer could not be loaded.");
                Logger::Shutdown();
                return false;
            }
            if (!userExists && !m_userConfig.Set("configuration.version",
                std::to_string(ConfigurationMigrationManager::CurrentVersion)))
            {
                Logger::Write(LogLevel::Error, L"Current configuration version could not be initialized.");
                Logger::Shutdown();
                return false;
            }
        }

        ConfigurationLayerStack layers(m_config);
        if (!layers.ApplyFile(projectPath, "Project", false, &layerIssues) ||
            (!m_configPath.empty() && !layers.ApplyFile(m_configPath, "User", false, &layerIssues)) ||
            !layers.ApplyCommandLine(commandLineOverrides, &layerIssues))
        {
            Logger::Write(LogLevel::Error, L"Configuration layering failed validation; no partial layer was applied.");
            Logger::Shutdown();
            return false;
        }
        layers.Commit(m_config);

        if (!m_config.Set("runtime.profile", ConfigurationProfileManager::Name(activeProfile)))
        {
            Logger::Write(LogLevel::Error, L"Selected configuration profile identity could not be applied.");
            Logger::Shutdown();
            return false;
        }
        Logger::Write(LogLevel::Info, L"Configuration layers composed: Defaults < Profile < Project < User < CommandLine.");

        const auto configuredArenaBytes = static_cast<std::size_t>(
            (std::clamp)(m_config.GetInt("memory.frame_arena_bytes", 1024 * 1024), 64 * 1024, 64 * 1024 * 1024));
        const auto configuredWorkers = static_cast<std::size_t>(
            (std::max)(0, m_config.GetInt("jobs.worker_count", 0)));
        const std::size_t selectedWorkers = workerCount != 0 ? workerCount : configuredWorkers;

        // Core runtime startup is executed by the dependency graph. The worker
        // pool depends on frame memory so shutdown is guaranteed to stop workers
        // before releasing the arena they may use.
        m_subsystems.Clear();
        const bool registered =
            m_subsystems.Register("frame-memory", {},
                [this, configuredArenaBytes]() {
                    try { m_frameArena = std::make_unique<LinearArena>(configuredArenaBytes); }
                    catch (...) { return false; }
                    return true;
                },
                [this]() {
                    if (m_frameArena) m_frameArena->Reset();
                    m_frameArena.reset();
                }) &&
            m_subsystems.Register("job-system", {"frame-memory"},
                [this, selectedWorkers]() { return m_jobs.Start(selectedWorkers); },
                [this]() {
                    const auto report = m_jobs.Shutdown();
                    if (report.exceededTimeout)
                        Logger::Write(LogLevel::Warning,
                            L"Job-system shutdown exceeded its grace period; safely waiting for active jobs to finish.");
                    if (!report.completed)
                        Logger::Write(LogLevel::Error,
                            L"Job-system shutdown was requested from a worker; the owning runtime must complete the join.");
                }) &&
            m_subsystems.Register("resource-manager", {"job-system"},
                [this]() { m_resources.BeginStartup(); return true; },
                [this]() { m_resources.BeginShutdown(); m_resources.Clear(); });

        std::string subsystemError;
        if (!registered || !m_subsystems.Initialize(&subsystemError))
        {
            Logger::Write(LogLevel::Error, L"Core subsystem initialization failed; initialized dependencies were rolled back.");
            m_subsystems.Clear();
            Logger::Shutdown();
            return false;
        }

        // Register real restart/stop callbacks for the runtime's core services.
        // Recovery of frame memory automatically quiesces and restarts its job-system dependents.
        m_faultRecovery.Clear();
        const bool recoveryRegistered =
            m_faultRecovery.RegisterSubsystem("frame-memory", {},
                [this]() { m_frameArena.reset(); return true; },
                [this, configuredArenaBytes]() {
                    try { m_frameArena = std::make_unique<LinearArena>(configuredArenaBytes); }
                    catch (...) { return false; }
                    return true;
                }) &&
            m_faultRecovery.RegisterSubsystem("job-system", {"frame-memory"},
                [this]() { m_jobs.Shutdown(); return true; },
                [this, selectedWorkers]() { return m_jobs.Start(selectedWorkers); });
        if (!recoveryRegistered)
        {
            m_subsystems.Shutdown();
            m_subsystems.Clear();
            m_faultRecovery.Clear();
            Logger::Write(LogLevel::Error, L"Runtime fault recovery handlers could not be registered.");
            Logger::Shutdown();
            return false;
        }

        m_faultRecovery.SetFaultObserver([this](const RuntimeFaultRecord& fault)
        {
            PublishRuntimeEvent(RuntimeEventKind::FaultReported, LifecycleState(),
                fault.subsystem, fault.message);
            PublishRuntimeEvent(RuntimeEventKind::SystemError, LifecycleState(),
                fault.subsystem, fault.message);
        });
        m_tasks.SetFaultHandler([this](const std::string& taskName, const std::string& message)
        {
            (void)m_faultRecovery.ReportFault(taskName, message, RuntimeFaultSeverity::Serious);
        });

        // Startup layer composition is silent; live updates publish after readiness.
        m_config.SetEventBus(&m_events);
        m_initialized = true;
        SaveConfiguration();
        m_events.Publish(EngineInitializedEvent{});
        PublishRuntimeEvent(RuntimeEventKind::EngineStarted, RuntimeLifecycleState::Running, "engine");
        Logger::Write(LogLevel::Info, L"Core engine services initialized.");
        return true;
    }

    void EngineRuntime::SaveConfiguration() const noexcept
    {
        if (m_configPath.empty()) return;
        try
        {
            std::error_code error;
            const auto parent = m_configPath.parent_path();
            if (!parent.empty()) std::filesystem::create_directories(parent, error);
            if (error || !m_userConfig.Save(m_configPath))
                Logger::Write(LogLevel::Warning, L"User configuration layer could not be saved.");
            else
            {
                std::string securityError;
                if (!ConfigurationSecurity::ApplyPrivateFilePermissions(m_configPath, &securityError))
                    Logger::Write(LogLevel::Error, L"Saved configuration permissions could not be restricted.");
            }
        }
        catch (...)
        {
            Logger::Write(LogLevel::Warning, L"User configuration save raised an exception.");
        }
    }

    void EngineRuntime::Shutdown() noexcept
    {
        // Joining the pool from one of its own workers is impossible. More importantly,
        // continuing teardown after JobSystem::Shutdown reports that condition would
        // release resources while other accepted jobs may still be using them. Record a
        // request and leave every subsystem alive for the owning thread to drain and join.
        if (m_jobs.CurrentWorkerIndex() != JobSystem::ExternalThreadIndex)
        {
            m_shutdownRequested.store(true, std::memory_order_release);
            Logger::Write(LogLevel::Warning,
                L"Engine shutdown was requested from a job worker; teardown is deferred to the engine-owning thread.");
            return;
        }
        if (!m_initialized) return;
        PublishRuntimeEvent(RuntimeEventKind::ShutdownBeginning, RuntimeLifecycleState::Stopping, "engine");
        SaveConfiguration();
        m_subsystems.Shutdown();
        m_tasks.SetFaultHandler({});
        m_faultRecovery.SetFaultObserver({});
        m_faultRecovery.Clear();
        try { m_events.Publish(EngineShutdownEvent{}); }
        catch (...) { Logger::Write(LogLevel::Warning, L"An engine shutdown event observer failed."); }
        m_config.SetEventBus(nullptr);
        m_events.Clear();
        m_initialized = false;
        m_shutdownRequested.store(false, std::memory_order_release);
        PublishRuntimeEvent(RuntimeEventKind::EngineStopped, RuntimeLifecycleState::Stopped, "engine");
        Logger::Write(LogLevel::Info, L"Core engine services shut down.");
        Logger::Shutdown();
    }
}
