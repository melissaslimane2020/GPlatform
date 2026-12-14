#include "GPlatform/Core/EngineRuntime.hpp"
#include "GPlatform/Core/Logger.hpp"
#include "GPlatform/Core/ConfigurationProfiles.hpp"

#include <algorithm>
#include <system_error>
#include <cstdlib>
#include <string>

namespace GPlatform::Core
{
    EngineRuntime::EngineRuntime() : m_resources(&m_events) {}
    EngineRuntime::~EngineRuntime() { Shutdown(); }

    bool EngineRuntime::Initialize(const std::filesystem::path& configPath,
                                   const std::size_t workerCount)
    {
        if (m_initialized) return true;
        (void)Logger::Initialize();
        m_configPath = configPath;

        // Defaults are retained when a persisted file only overrides selected settings.
        m_config.Set("renderer.vsync", "true");
        m_config.Set("editor.auto_save", "false");
        m_config.Set("editor.auto_save_interval_seconds", "120");
        m_config.Set("jobs.worker_count", "0");
        m_config.Set("memory.frame_arena_bytes", "1048576");

        // Environment selection is explicit and validated. The editor profile is
        // the safe default; deployments can select Production/Player without rebuild.
        const char* requestedProfile = std::getenv("GPLATFORM_PROFILE");
        ConfigurationProfile activeProfile = ConfigurationProfile::Editor;
        if (requestedProfile && *requestedProfile)
        {
            if (!ConfigurationProfileManager::Parse(requestedProfile, activeProfile))
            {
                Logger::Write(LogLevel::Error, L"GPLATFORM_PROFILE names an unknown configuration profile.");
                Logger::Shutdown();
                return false;
            }
        }
        std::vector<ConfigurationValidationIssue> profileIssues;
        if (!ConfigurationProfileManager::Load(activeProfile,
            std::filesystem::current_path() / "Config" / "Profiles", m_config, &profileIssues))
        {
            Logger::Write(LogLevel::Error, L"Selected configuration profile could not be loaded.");
            Logger::Shutdown();
            return false;
        }
        Logger::Write(LogLevel::Info, L"Configuration profile loaded.");

        if (!m_configPath.empty())
        {
            std::error_code error;
            const bool exists = std::filesystem::exists(m_configPath, error);
            if (error || (exists && !m_config.Load(m_configPath)))
            {
                Logger::Write(LogLevel::Error, L"Engine configuration could not be loaded.");
                Logger::Shutdown();
                return false;
            }
        }

        // Persisted user values may override profile defaults, but never the selected identity.
        if (!m_config.Set("runtime.profile", ConfigurationProfileManager::Name(activeProfile)))
        {
            Logger::Write(LogLevel::Error, L"Selected configuration profile identity could not be applied.");
            Logger::Shutdown();
            return false;
        }

        const auto configuredArenaBytes = static_cast<std::size_t>(
            (std::clamp)(m_config.GetInt("memory.frame_arena_bytes", 1024 * 1024), 64 * 1024, 64 * 1024 * 1024));
        try { m_frameArena = std::make_unique<LinearArena>(configuredArenaBytes); }
        catch (...)
        {
            Logger::Write(LogLevel::Error, L"Frame memory arena could not be initialized.");
            Logger::Shutdown();
            return false;
        }

        const auto configuredWorkers = static_cast<std::size_t>(
            (std::max)(0, m_config.GetInt("jobs.worker_count", 0)));
        const std::size_t selectedWorkers = workerCount != 0 ? workerCount : configuredWorkers;
        if (!m_jobs.Start(selectedWorkers))
        {
            Logger::Write(LogLevel::Error, L"Engine worker pool could not be started.");
            Logger::Shutdown();
            return false;
        }

        m_initialized = true;
        SaveConfiguration();
        m_events.Publish(EngineInitializedEvent{});
        Logger::Write(LogLevel::Info, L"Core engine services initialized.");
        return true;
    }

    void EngineRuntime::SaveConfiguration() const noexcept
    {
        if (m_configPath.empty()) return;
        try
        {
            std::error_code error;
            std::filesystem::create_directories(m_configPath.parent_path(), error);
            if (error || !m_config.Save(m_configPath))
                Logger::Write(LogLevel::Warning, L"Engine configuration could not be saved.");
        }
        catch (...)
        {
            Logger::Write(LogLevel::Warning, L"Engine configuration save raised an exception.");
        }
    }

    void EngineRuntime::Shutdown() noexcept
    {
        if (!m_initialized) return;
        SaveConfiguration();
        m_jobs.Shutdown();
        try { m_events.Publish(EngineShutdownEvent{}); }
        catch (...) { Logger::Write(LogLevel::Warning, L"An engine shutdown event observer failed."); }
        m_resources.Clear();
        m_events.Clear();
        if (m_frameArena) m_frameArena->Reset();
        m_frameArena.reset();
        m_initialized = false;
        Logger::Write(LogLevel::Info, L"Core engine services shut down.");
        Logger::Shutdown();
    }
}
