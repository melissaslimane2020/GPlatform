#pragma once

// Level 6 editor compatibility facade. The owned implementations remain in
// Level 1: EventBus, JobSystem, ResourceManager, ConfigurationService and
// MemoryResources. This header intentionally contains no parallel engine code.

#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Core/ResourceManager.hpp"
#include "GPlatform/Configuration/ConfigurationService.hpp"
#include "GPlatform/Configuration/ConfigurationStore.hpp"
#include "Engine/Memory/LinearArena.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <limits>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace GPlatform::Core {

class EngineRuntime final {
public:
    class ConfigurationView final {
    public:
        explicit ConfigurationView(Configuration::ConfigurationService& service) noexcept
            : service_(&service) {}

        [[nodiscard]] bool GetBool(const std::string& key, bool fallback) const {
            const auto value = Read(key);
            if (!value) return fallback;
            if (const auto* boolean = std::get_if<bool>(&value->Data())) return *boolean;
            return fallback;
        }

        [[nodiscard]] int GetInt(const std::string& key, int fallback) const {
            const auto value = Read(key);
            if (!value) return fallback;
            if (const auto* integer = std::get_if<std::int64_t>(&value->Data())) {
                if (*integer < static_cast<std::int64_t>((std::numeric_limits<int>::min)()) ||
                    *integer > static_cast<std::int64_t>((std::numeric_limits<int>::max)()))
                    return fallback;
                return static_cast<int>(*integer);
            }
            return fallback;
        }

        [[nodiscard]] bool Set(const std::string& key, Configuration::ConfigurationValue value) {
            const auto path = Configuration::ConfigurationPath::Parse(key);
            return path && static_cast<bool>(service_->Set(path.Value(), std::move(value)));
        }

    private:
        [[nodiscard]] std::optional<Configuration::ConfigurationValue> Read(
            const std::string& key) const {
            const auto path = Configuration::ConfigurationPath::Parse(key);
            if (!path) return std::nullopt;
            return service_->Get(path.Value());
        }

        Configuration::ConfigurationService* service_;
    };

    EngineRuntime() = default;
    EngineRuntime(const EngineRuntime&) = delete;
    EngineRuntime& operator=(const EngineRuntime&) = delete;
    ~EngineRuntime() noexcept { Shutdown(); }

    [[nodiscard]] bool Initialize(const std::filesystem::path& configurationPath) {
        if (initialized_) return true;
        if (configurationPath.empty()) {
            lastError_ = "A configuration file path is required.";
            return false;
        }

        try {
            std::error_code pathError;
            const bool configurationExists = std::filesystem::exists(configurationPath, pathError);
            if (pathError) {
                lastError_ = "The editor configuration path could not be inspected.";
                return false;
            }
            auto store = Configuration::CreateFileConfigurationStore(configurationPath.string());
            if (!store) {
                lastError_ = "The canonical configuration store could not be created.";
                return false;
            }
            // A first launch starts from a real, versioned canonical snapshot;
            // existing invalid files are never silently replaced.
            if (!configurationExists &&
                !store->Save(Configuration::ConfigurationSnapshot{})) {
                lastError_ = "The initial editor configuration snapshot could not be created.";
                return false;
            }
            auto candidateConfiguration = std::make_unique<Configuration::ConfigurationService>(
                std::move(store));
            if (!candidateConfiguration->Load()) {
                lastError_ = "The canonical configuration service could not load the editor configuration.";
                return false;
            }

            ConfigurationView candidateView(*candidateConfiguration);
            if (!candidateView.Set("renderer.vsync",
                    Configuration::ConfigurationValue(candidateView.GetBool("renderer.vsync", true))) ||
                !candidateView.Set("editor.auto_save",
                    Configuration::ConfigurationValue(candidateView.GetBool("editor.auto_save", false))) ||
                !candidateView.Set("editor.auto_save_interval_seconds",
                    Configuration::ConfigurationValue(candidateView.GetInt(
                        "editor.auto_save_interval_seconds", 120))) ||
                !candidateView.Set("jobs.worker_count",
                    Configuration::ConfigurationValue(candidateView.GetInt("jobs.worker_count", 0))) ||
                !candidateView.Set("memory.frame_arena_bytes",
                    Configuration::ConfigurationValue(candidateView.GetInt(
                        "memory.frame_arena_bytes", 1024 * 1024)))) {
                lastError_ = "Default editor configuration could not be committed.";
                return false;
            }

            const auto configuredWorkers = static_cast<std::size_t>(
                (std::max)(0, candidateView.GetInt("jobs.worker_count", 0)));
            if (!jobs_.Start(configuredWorkers)) {
                lastError_ = "The Level 1 JobSystem could not be started.";
                return false;
            }

            const auto configuredArenaBytes = static_cast<std::size_t>(
                (std::clamp)(candidateView.GetInt("memory.frame_arena_bytes", 1024 * 1024),
                    64 * 1024, 64 * 1024 * 1024));
            try {
                frameMemory_ = std::make_unique<Engine::LinearArena>(configuredArenaBytes);
            } catch (...) {
                (void)jobs_.Shutdown();
                lastError_ = "The Level 1 frame-memory arena could not be created.";
                return false;
            }

            configurationPath_ = configurationPath;
            configuration_ = std::move(candidateConfiguration);
            configurationView_ = std::make_unique<ConfigurationView>(*configuration_);
            initialized_ = true;
            lastError_.clear();
            return true;
        } catch (const std::exception& exception) {
            (void)jobs_.Shutdown();
            lastError_ = exception.what();
            return false;
        } catch (...) {
            (void)jobs_.Shutdown();
            lastError_ = "Unknown failure while initializing the editor runtime bridge.";
            return false;
        }
    }

    void BeginFrame() noexcept {
        if (initialized_ && frameMemory_) frameMemory_->reset();
    }

    void Shutdown() noexcept {
        if (!initialized_ && !configuration_ && !frameMemory_) return;

        // Drain workers before releasing resources they may still reference.
        (void)jobs_.Shutdown();
        resources_.Clear();
        if (configuration_) {
            (void)configuration_->Flush();
            configurationView_.reset();
            configuration_.reset();
        }
        frameMemory_.reset();
        configurationPath_.clear();
        initialized_ = false;
    }

    [[nodiscard]] bool IsInitialized() const noexcept { return initialized_; }
    [[nodiscard]] const std::string& GetLastError() const noexcept { return lastError_; }

    [[nodiscard]] ResourceManager& Resources() noexcept { return resources_; }
    [[nodiscard]] EventBus& Events() noexcept { return events_; }
    [[nodiscard]] JobSystem& Jobs() noexcept { return jobs_; }
    [[nodiscard]] ConfigurationView& Config() noexcept { return *configurationView_; }
    [[nodiscard]] Engine::LinearArena& FrameMemory() noexcept { return *frameMemory_; }

private:
    EventBus events_;
    JobSystem jobs_;
    ResourceManager resources_;
    std::unique_ptr<Configuration::ConfigurationService> configuration_;
    std::unique_ptr<ConfigurationView> configurationView_;
    std::unique_ptr<Engine::LinearArena> frameMemory_;
    std::filesystem::path configurationPath_;
    std::string lastError_;
    bool initialized_{false};
};

} // namespace GPlatform::Core
