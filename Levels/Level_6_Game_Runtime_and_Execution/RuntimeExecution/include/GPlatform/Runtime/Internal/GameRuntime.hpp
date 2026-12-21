#pragma once

#include "GPlatform/Audio/AudioEngine.hpp"
#include "GPlatform/Core/Configuration.hpp"
#include "GPlatform/Core/ConfigurationProfiles.hpp"
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/ResourceManager.hpp"
#include "GPlatform/Core/JobSystem.hpp"
#include "GPlatform/Core/RuntimeTaskCoordinator.hpp"
#include "GPlatform/Core/StateMachine.hpp"
#include "GPlatform/Input/InputSystem.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Project/ProjectManager.hpp"
#include "GPlatform/Runtime/GameSessionController.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

#include <cstddef>
#include <cstdlib>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <array>
#include <cmath>
#include <unordered_map>
#include <string>
#include <system_error>
#include <vector>
#include <utility>

namespace GPlatform::Runtime
{
    enum class GameRuntimeState
    {
        Uninitialized,
        Initializing,
        Ready,
        SceneLoaded,
        Playing,
        ShuttingDown,
        Failed
    };

    struct GameRuntimeStateChangedEvent
    {
        GameRuntimeState previous = GameRuntimeState::Uninitialized;
        GameRuntimeState current = GameRuntimeState::Uninitialized;
    };

    // Published once per rendered frame before fixed-step simulation. Systems
    // that need frame-rate-dependent work subscribe here; deterministic gameplay
    // belongs in the fixed-step Scene::SystemScheduler instead.
    struct RuntimeFrameUpdateEvent
    {
        double deltaSeconds = 0.0;
    };

    struct RuntimeContext
    {
        Core::Configuration& configuration;
        Core::EventBus& events;
        Core::ResourceManager& resources;
        Input::InputSystem* input = nullptr;
        Scene::Scene* scene = nullptr;
    };

    enum class RuntimeAudioTransportCommand : std::uint8_t { Play, Pause, Resume, Stop, Restart };
    struct RuntimeAudioPlaybackState
    {
        bool valid = false;
        bool playing = false;
        bool paused = false;
        bool failed = false;
        std::uint64_t cursorFrames = 0;
        std::uint64_t lengthFrames = 0;
    };

    // Public, editor-independent runtime facade. A host owns the platform window
    // and forwards its input messages; rendering is supplied as a host callback.
    // Captured on the runtime owner thread and safe to retain on resource workers.
    struct RuntimeAssetSnapshot final
    {
        std::shared_ptr<const Project::AssetRegistrySnapshot> registry;
        std::filesystem::path projectRoot;
        std::uint64_t runtimeRevision = 0;
        [[nodiscard]] bool Valid() const noexcept
        { return registry && !projectRoot.empty(); }
    };

    // Application-facing compatibility facade: session and frame execution are delegated
    // to GameSessionController and FrameExecutionPipeline; this is not a second frame loop.
    class GameRuntime final
    {
    public:
        explicit GameRuntime(FixedTimestepConfig config = {})
            : m_resources(&m_events), m_session(config) {}
        GameRuntime(const GameRuntime&) = delete;
        GameRuntime& operator=(const GameRuntime&) = delete;

        [[nodiscard]] bool Initialize(const std::filesystem::path& configurationPath = {},
            Core::ConfigurationProfile defaultProfile = Core::ConfigurationProfile::Editor)
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_session.TraceRecorder(), "Runtime.Initialize");
            if (m_stateMachine.Current() != GameRuntimeState::Uninitialized) return false;
            SetState(GameRuntimeState::Initializing);

            Core::Configuration candidate;
            Core::ConfigurationProfile activeProfile = defaultProfile;
            if (const char* requestedProfile = std::getenv("GPLATFORM_PROFILE");
                requestedProfile && *requestedProfile &&
                !Core::ConfigurationProfileManager::Parse(requestedProfile, activeProfile))
            {
                m_lastError = "GPLATFORM_PROFILE names an unknown configuration profile.";
                SetState(GameRuntimeState::Uninitialized);
                return false;
            }
            std::vector<Core::ConfigurationValidationIssue> profileIssues;
            if (!Core::ConfigurationProfileManager::Load(activeProfile,
                std::filesystem::current_path() / "Config" / "Profiles", candidate, &profileIssues))
            {
                m_lastError = "Selected runtime configuration profile could not be loaded.";
                SetState(GameRuntimeState::Uninitialized);
                return false;
            }

            if (!configurationPath.empty())
            {
                std::error_code error;
                const bool exists = std::filesystem::exists(configurationPath, error);
                if (error || (exists && !candidate.Load(configurationPath)))
                {
                    m_lastError = "Runtime configuration could not be loaded.";
                    SetState(GameRuntimeState::Uninitialized);
                    return false;
                }
            }

            if (!candidate.Set("runtime.profile", Core::ConfigurationProfileManager::Name(activeProfile)))
            {
                m_lastError = "Selected runtime configuration profile identity could not be applied.";
                SetState(GameRuntimeState::Uninitialized);
                return false;
            }

            const auto configuredWorkers = static_cast<std::size_t>(
                (std::max)(0, candidate.GetInt("jobs.worker_count", 0)));
            if (!m_jobs.Start(configuredWorkers))
            {
                m_lastError = "Runtime worker pool could not be started.";
                SetState(GameRuntimeState::Uninitialized);
                return false;
            }

            m_configuration = std::move(candidate);
            m_configurationPath = configurationPath;
            m_lastError.clear();
            SetState(GameRuntimeState::Ready);
            return true;
        }

        [[nodiscard]] bool LoadProject(const std::filesystem::path& manifestPath)
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_session.TraceRecorder(), "Runtime.LoadProject");
            if (m_stateMachine.Current() == GameRuntimeState::Uninitialized || m_stateMachine.Current() == GameRuntimeState::Playing)
                return Fail("Runtime must be initialized and stopped before loading a project.");

            Project::ProjectManager candidateProject;
            if (!candidateProject.Open(manifestPath))
                return Fail("Project manifest is invalid or unsupported.");

            const auto* manifest = candidateProject.GetManifest();
            if (!manifest) return Fail("Project manifest was not retained after loading.");

            Project::AssetRegistry candidateAssets;
            if (!candidateAssets.Scan(candidateProject.GetRootDirectory(), manifest->assetDirectory))
                return Fail("Project asset registry could not be loaded.");

            auto candidateScene = std::make_unique<Scene::Scene>();
            const auto scenePath = candidateProject.GetRootDirectory() / manifest->startScene;
            if (!Scene::SceneSerializer::Load(*candidateScene, scenePath))
                return Fail("Project startup scene could not be loaded.");

            ReleaseRuntimeAudioSources();
            m_audio.StopAll();
            m_resources.Clear();
            ++m_assetRevision;
            m_assets = std::move(candidateAssets);
            m_project = std::move(candidateProject);
            m_loadedScene = std::move(candidateScene);
            m_loadedScene->world.SetEventBus(&m_events);
            m_loadedScenePath = scenePath;
            SetState(GameRuntimeState::SceneLoaded);
            m_lastError.clear();
            return true;
        }

        [[nodiscard]] bool LoadScene(const std::filesystem::path& scenePath)
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_session.TraceRecorder(), "Runtime.LoadScene");
            if (m_stateMachine.Current() == GameRuntimeState::Uninitialized || m_stateMachine.Current() == GameRuntimeState::Playing)
                return Fail("Runtime must be initialized and stopped before loading a scene.");

            auto candidate = std::make_unique<Scene::Scene>();
            if (!Scene::SceneSerializer::Load(*candidate, scenePath))
                return Fail("Scene file is invalid or unsupported.");

            ReleaseRuntimeAudioSources();
            m_audio.StopAll();
            m_loadedScene = std::move(candidate);
            m_loadedScene->world.SetEventBus(&m_events);
            m_loadedScenePath = scenePath;
            m_resources.Clear();
            ++m_assetRevision;
            m_assets.Clear();
            m_project.Close();
            SetState(GameRuntimeState::SceneLoaded);
            m_lastError.clear();
            return true;
        }

        // Editor integration: run an isolated snapshot of the editor-authored scene.
        [[nodiscard]] bool Start(const Scene::Scene* sourceScene, Input::InputSystem& input)
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_session.TraceRecorder(), "Runtime.Start");
            if (m_stateMachine.Current() == GameRuntimeState::Uninitialized || m_stateMachine.Current() == GameRuntimeState::Playing)
                return Fail("Runtime is not ready to start.");
            if (!m_session.Start(sourceScene, input, &m_events))
                return Fail("Runtime scene snapshot could not be created.");
            m_activeInput = &input;
            m_audioInitializationFailedForSession = false;
            SetState(GameRuntimeState::Playing);
            m_lastError.clear();
            BeginRuntimeAudioSources();
            return true;
        }

        // Standalone-host integration: start the scene loaded from a project/file.
        [[nodiscard]] bool Start(Input::InputSystem& input)
        {
            if (!m_loadedScene) return Fail("No project startup scene or scene file is loaded.");
            return Start(m_loadedScene.get(), input);
        }

        template<class ProcessInput, class Render>
        [[nodiscard]] FrameExecutionResult TickFrame(double frameDeltaSeconds,
            ProcessInput&& processInput, Render&& render)
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_session.TraceRecorder(), "Runtime.TickFrame");
            if (m_stateMachine.Current() != GameRuntimeState::Playing || !m_activeInput)
            {
                FrameExecutionResult result{};
                result.error = "Runtime is not in the Playing state.";
                return result;
            }

            return m_session.AdvanceFrame(frameDeltaSeconds, *m_activeInput,
                std::forward<ProcessInput>(processInput),
                [this](double deltaSeconds)
                {
                    m_events.Publish(RuntimeFrameUpdateEvent{deltaSeconds});
                },
                [this, &render, frameDeltaSeconds](double interpolationAlpha)
                {
                    // Fixed-step simulation has completed; publish final world
                    // transforms to audio before the host renders this frame.
                    if (auto* scene = m_session.GetRuntimeScene())
                        SynchronizeRuntimeAudioSources(scene->world, frameDeltaSeconds);
                    std::invoke(std::forward<Render>(render), interpolationAlpha);
                }, &m_tasks, &m_jobs);
        }

        template<class Render>
        [[nodiscard]] FixedTimestepResult Tick(double frameDeltaSeconds, Render&& render)
        {
            const auto result = TickFrame(frameDeltaSeconds,
                [](Input::InputSystem&) { return true; },
                std::forward<Render>(render));
            return result.timing;
        }

        void Stop() noexcept
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_session.TraceRecorder(), "Runtime.Stop");
            if (m_stateMachine.Current() != GameRuntimeState::Playing) return;
            ReleaseRuntimeAudioSources();
            if (m_activeInput) m_session.Stop(*m_activeInput);
            m_activeInput = nullptr;
            m_audioInitializationFailedForSession = false;
            SetState(m_loadedScene ? GameRuntimeState::SceneLoaded : GameRuntimeState::Ready);
        }

        void Shutdown() noexcept
        {
            ::GPlatform::Diagnostics::SpanScope lifecycleTrace(m_session.TraceRecorder(), "Runtime.Shutdown");
            if (m_stateMachine.Current() == GameRuntimeState::Uninitialized) return;
            Stop();
            SetState(GameRuntimeState::ShuttingDown);
            // Drain and join workers before releasing runtime resources they may access.
            m_jobs.Shutdown();
            ReleaseRuntimeAudioSources();
            m_audio.Shutdown();
            if (!m_configurationPath.empty())
            {
                try
                {
                    std::error_code error;
                    const auto parent = m_configurationPath.parent_path();
                    if (!parent.empty()) std::filesystem::create_directories(parent, error);
                    if (!error) (void)m_configuration.Save(m_configurationPath);
                }
                catch (...) { /* Shutdown must remain noexcept. */ }
            }
            m_loadedScene.reset();
            m_loadedScenePath.clear();
            m_resources.Clear();
            ++m_assetRevision;
            m_assets.Clear();
            m_project.Close();
            m_configuration.Clear();
            m_configurationPath.clear();
            m_lastError.clear();
            SetState(GameRuntimeState::Uninitialized);
            m_events.Clear();
        }

        [[nodiscard]] GameRuntimeState GetState() const noexcept { return m_stateMachine.Current(); }
        [[nodiscard]] bool CanTransitionTo(GameRuntimeState next) const noexcept
        {
            return m_stateMachine.CanTransition(next);
        }
        [[nodiscard]] std::size_t GetStateTransitionCount() const noexcept
        {
            return m_stateMachine.TransitionCount();
        }
        [[nodiscard]] Core::Configuration& Config() noexcept { return m_configuration; }
        [[nodiscard]] const Core::Configuration& Config() const noexcept { return m_configuration; }
        [[nodiscard]] Core::EventBus& Events() noexcept { return m_events; }
        [[nodiscard]] Core::ResourceManager& Resources() noexcept { return m_resources; }
        [[nodiscard]] Core::JobSystem& Jobs() noexcept { return m_jobs; }
        [[nodiscard]] Core::RuntimeTaskCoordinator& Tasks() noexcept { return m_tasks; }
        [[nodiscard]] RuntimeDiagnostics& Diagnostics() noexcept { return m_session.Diagnostics(); }
        [[nodiscard]] const RuntimeDiagnostics& Diagnostics() const noexcept { return m_session.Diagnostics(); }
        [[nodiscard]] ::GPlatform::Diagnostics::Tracer& TraceRecorder() noexcept { return m_session.TraceRecorder(); }
        [[nodiscard]] const ::GPlatform::Diagnostics::Tracer& TraceRecorder() const noexcept { return m_session.TraceRecorder(); }
        [[nodiscard]] RuntimeTelemetrySnapshot GetTelemetrySnapshot() const { return m_session.Diagnostics().Snapshot(); }
        [[nodiscard]] RuntimeContext GetContext() noexcept
        {
            return RuntimeContext{m_configuration, m_events, m_resources, m_activeInput, GetCurrentScene()};
        }
        [[nodiscard]] bool IsPlaying() const noexcept { return m_stateMachine.Current() == GameRuntimeState::Playing; }
        [[nodiscard]] const std::string& GetLastError() const noexcept { return m_lastError; }
        [[nodiscard]] const std::filesystem::path& GetLoadedScenePath() const noexcept { return m_loadedScenePath; }
        [[nodiscard]] const Project::ProjectManager& GetProject() const noexcept { return m_project; }
        [[nodiscard]] const std::vector<Project::AssetRecord>& GetAssets() const noexcept { return m_assets.GetAssets(); }
        // Capture all mutable project/registry state on the caller thread. Workers
        // receive only this immutable registry snapshot and copied root path.
        [[nodiscard]] RuntimeAssetSnapshot CaptureAssetSnapshot() const
        {
            RuntimeAssetSnapshot snapshot;
            if (!m_project.IsOpen()) return snapshot;
            snapshot.projectRoot = m_project.GetRootDirectory();
            snapshot.registry = m_assets.CaptureSnapshot();
            snapshot.runtimeRevision = m_assetRevision;
            return snapshot;
        }
        [[nodiscard]] std::shared_ptr<std::vector<std::byte>> LoadAssetBytes(const std::string& assetGuid)
        {
            if (!m_project.IsOpen()) return {};
            return m_assets.LoadBytesById(assetGuid, m_project.GetRootDirectory(), m_resources);
        }
        [[nodiscard]] std::shared_ptr<Project::MeshAsset> LoadModelAsset(const std::string& assetGuid)
        {
            if (!m_project.IsOpen() || assetGuid.empty()) return {};
            Project::AssetPipeline pipeline(m_assets, m_resources, m_project.GetRootDirectory());
            return pipeline.LoadModel(assetGuid);
        }
        [[nodiscard]] std::shared_ptr<Project::MaterialDefinition> LoadMaterialAsset(const std::string& assetGuid)
        {
            if (!m_project.IsOpen() || assetGuid.empty()) return {};
            Project::AssetPipeline pipeline(m_assets, m_resources, m_project.GetRootDirectory());
            return pipeline.LoadMaterialById(assetGuid);
        }
        [[nodiscard]] std::shared_ptr<Project::TextureAsset> LoadTextureAsset(const std::string& assetGuid)
        {
            if (!m_project.IsOpen() || assetGuid.empty()) return {};
            Project::AssetPipeline pipeline(m_assets, m_resources, m_project.GetRootDirectory());
            return pipeline.LoadTexture(assetGuid);
        }

        [[nodiscard]] bool InitializeAudio(const Audio::AudioEngineConfig& config = {})
        {
            if (m_stateMachine.Current() == GameRuntimeState::Uninitialized ||
                m_stateMachine.Current() == GameRuntimeState::ShuttingDown) return false;
            if (m_audio.IsInitialized()) return true;
            if (!m_audio.Initialize(config))
            {
                m_lastError = m_audio.GetLastError();
                return false;
            }
            m_lastError.clear();
            return true;
        }

        [[nodiscard]] bool SetAudioEngineConfig(const Audio::AudioEngineConfig& config) noexcept
        {
            if (m_audio.IsInitialized()) return false;
            m_audioConfig = config;
            return true;
        }

        [[nodiscard]] std::size_t GetRuntimeAudioSourceCount() const noexcept
        {
            return m_runtimeAudioSources.size();
        }

        [[nodiscard]] std::size_t GetRuntimeAudioPlayingCount() const noexcept
        {
            std::size_t count = 0;
            for (const auto& item : m_runtimeAudioSources)
                if (item.second.voice.IsPlaying()) ++count;
            return count;
        }

        // Read-only runtime diagnostic used by tools and integration tests to
        // verify the last world-space transform successfully applied through the live AudioVoice setters.
        [[nodiscard]] bool GetRuntimeAudioSpatialState(Scene::EntityId entityId,
            const std::string& sourceId, std::array<float, 3>& position,
            std::array<float, 3>& direction, std::array<float, 3>& velocity) const noexcept
        {
            const auto* scene = m_session.GetRuntimeScene();
            if (!scene || sourceId.empty()) return false;
            const auto handle = scene->world.GetHandle(entityId);
            if (!handle) return false;
            const RuntimeAudioSourceKey key{handle.world, handle.id, handle.generation, sourceId};
            const auto found = m_runtimeAudioSources.find(key);
            if (found == m_runtimeAudioSources.end() || !found->second.hasPosition ||
                !found->second.hasDirection || !found->second.voice) return false;
            position = found->second.lastPosition;
            direction = found->second.lastDirection;
            velocity = found->second.lastVelocity;
            return true;
        }

        // Transport controls target one stable AudioSourceSettings::sourceId on one live entity.
        // They never fall back to another source on the same entity.
        [[nodiscard]] bool ControlRuntimeAudioSource(Scene::EntityId entityId, const std::string& sourceId,
            RuntimeAudioTransportCommand command) noexcept
        {
            if (!IsPlaying() || entityId == 0 || sourceId.empty()) return false;
            const auto* scene = m_session.GetRuntimeScene();
            if (!scene) return false;
            const auto handle = scene->world.GetHandle(entityId);
            if (!handle) return false;
            const RuntimeAudioSourceKey key{handle.world, handle.id, handle.generation, sourceId};
            const auto found = m_runtimeAudioSources.find(key);
            if (found == m_runtimeAudioSources.end() || found->second.failed || !found->second.voice) return false;
            auto& voice = found->second.voice;
            switch (command)
            {
            case RuntimeAudioTransportCommand::Play:
            {
                std::uint64_t cursor = 0, length = 0;
                if (voice.GetCursorInPcmFrames(cursor) && voice.GetLengthInPcmFrames(length) &&
                    length != 0 && cursor >= length && !voice.IsPaused())
                    (void)voice.Stop();
                return voice.Play();
            }
            case RuntimeAudioTransportCommand::Pause: return voice.Pause();
            case RuntimeAudioTransportCommand::Resume: return voice.IsPaused() && voice.Play();
            case RuntimeAudioTransportCommand::Stop: return voice.Stop();
            case RuntimeAudioTransportCommand::Restart:
                return voice.Stop() && voice.Play();
            }
            return false;
        }

        [[nodiscard]] bool SeekRuntimeAudioSource(Scene::EntityId entityId, const std::string& sourceId,
            std::uint64_t frame) noexcept
        {
            if (!IsPlaying() || entityId == 0 || sourceId.empty()) return false;
            const auto* scene = m_session.GetRuntimeScene();
            if (!scene) return false;
            const auto handle = scene->world.GetHandle(entityId);
            if (!handle) return false;
            const RuntimeAudioSourceKey key{handle.world, handle.id, handle.generation, sourceId};
            const auto found = m_runtimeAudioSources.find(key);
            return found != m_runtimeAudioSources.end() && !found->second.failed &&
                found->second.voice && found->second.voice.SeekToPcmFrame(frame);
        }

        [[nodiscard]] bool GetRuntimeAudioSourcePlaybackState(Scene::EntityId entityId,
            const std::string& sourceId, RuntimeAudioPlaybackState& result) const noexcept
        {
            result = {};
            if (!IsPlaying() || entityId == 0 || sourceId.empty()) return false;
            const auto* scene = m_session.GetRuntimeScene();
            if (!scene) return false;
            const auto handle = scene->world.GetHandle(entityId);
            if (!handle) return false;
            const RuntimeAudioSourceKey key{handle.world, handle.id, handle.generation, sourceId};
            const auto found = m_runtimeAudioSources.find(key);
            if (found == m_runtimeAudioSources.end()) return false;
            const auto& state = found->second;
            result.failed = state.failed;
            result.valid = static_cast<bool>(state.voice);
            if (!result.valid) return true;
            result.playing = state.voice.IsPlaying();
            result.paused = state.voice.IsPaused();
            (void)state.voice.GetCursorInPcmFrames(result.cursorFrames);
            (void)state.voice.GetLengthInPcmFrames(result.lengthFrames);
            return true;
        }

        void ShutdownAudio() noexcept { m_audio.Shutdown(); }
        [[nodiscard]] Audio::AudioEngine& Audio() noexcept { return m_audio; }
        [[nodiscard]] const Audio::AudioEngine& Audio() const noexcept { return m_audio; }

        [[nodiscard]] Audio::AudioVoice PlayAudioAsset(const std::string& assetGuid,
            const Audio::AudioPlaybackOptions& options = {})
        {
            if (!m_project.IsOpen() || !m_audio.IsInitialized() || assetGuid.empty()) return {};
            const auto* asset = m_assets.FindById(assetGuid);
            if (!asset || asset->type != Project::AssetType::Audio) return {};
            return m_audio.PlayFile(m_project.GetRootDirectory() / asset->relativePath, options);
        }
        [[nodiscard]] std::size_t GetLoadedResourceCount() const noexcept { return m_resources.Count(); }
        [[nodiscard]] std::uint64_t GetAssetRevision() const noexcept { return m_assetRevision; }

        [[nodiscard]] Scene::Scene* GetCurrentScene() noexcept
        {
            return IsPlaying() ? m_session.GetRuntimeScene() : m_loadedScene.get();
        }
        [[nodiscard]] const Scene::Scene* GetCurrentScene() const noexcept
        {
            return IsPlaying() ? m_session.GetRuntimeScene() : m_loadedScene.get();
        }
        [[nodiscard]] Scene::Scene* GetRuntimeScene() noexcept { return m_session.GetRuntimeScene(); }
        [[nodiscard]] const Scene::Scene* GetRuntimeScene() const noexcept { return m_session.GetRuntimeScene(); }
        [[nodiscard]] Scene::SystemScheduler& Systems() noexcept { return m_session.Systems(); }
        [[nodiscard]] const Scene::SystemScheduler& Systems() const noexcept { return m_session.Systems(); }
        [[nodiscard]] double GetInterpolationAlpha() const noexcept { return m_session.GetInterpolationAlpha(); }

    private:
        struct RuntimeAudioSourceKey
        {
            std::uint64_t world = 0;
            Scene::EntityId entity = 0;
            std::uint32_t generation = 0;
            std::string sourceId;
            friend bool operator==(const RuntimeAudioSourceKey&, const RuntimeAudioSourceKey&) = default;
        };

        struct RuntimeAudioSourceKeyHash
        {
            std::size_t operator()(const RuntimeAudioSourceKey& key) const noexcept
            {
                std::size_t value = std::hash<std::uint64_t>{}(key.world);
                value ^= std::hash<std::uint64_t>{}(key.entity) + 0x9e3779b9u + (value << 6) + (value >> 2);
                value ^= std::hash<std::uint32_t>{}(key.generation) + 0x9e3779b9u + (value << 6) + (value >> 2);
                value ^= std::hash<std::string>{}(key.sourceId) + 0x9e3779b9u + (value << 6) + (value >> 2);
                return value;
            }
        };

        struct RuntimeAudioSourceState
        {
            Audio::AudioVoice voice;
            std::string assetGuid;
            std::string bus;
            float volume = 1.0f;
            float pitch = 1.0f;
            bool looping = false;
            bool stream = false;
            bool spatialized = false;
            float minDistance = 1.0f;
            float maxDistance = 100.0f;
            float dopplerFactor = 1.0f;
            float priority = 1.0f;
            float spatialBlend = 0.0f;
            std::array<float, 3> lastPosition{};
            std::array<float, 3> lastDirection{0.0f, 0.0f, -1.0f};
            std::array<float, 3> lastVelocity{};
            bool hasPosition = false;
            bool hasDirection = false;
            bool failed = false;
            std::uint64_t lastSeenFrame = 0;
        };

        void BeginRuntimeAudioSources()
        {
            auto* scene = m_session.GetRuntimeScene();
            if (!scene) return;
            bool hasSources = false;
            scene->world.ForEach<Scene::AudioSourceComponent>(
                [&hasSources](Scene::EntityId, Scene::AudioSourceComponent& component)
                {
                    if (!component.sources.empty()) hasSources = true;
                });
            if (!hasSources) return;

            SynchronizeRuntimeAudioSources(scene->world, 0.0);
        }

        void SynchronizeRuntimeAudioSources(Scene::World& world, double frameDeltaSeconds)
        {
            const float safeDeltaSeconds = std::isfinite(frameDeltaSeconds) &&
                frameDeltaSeconds > 1.0e-6 ? static_cast<float>(frameDeltaSeconds) : 0.0f;
            if (!m_audio.IsInitialized())
            {
                if (m_audioInitializationFailedForSession) return;
                bool hasSources = false;
                world.ForEach<Scene::AudioSourceComponent>(
                    [&hasSources](Scene::EntityId, Scene::AudioSourceComponent& component)
                    {
                        if (!component.sources.empty()) hasSources = true;
                    });
                if (!hasSources) return;
                if (!InitializeAudio(m_audioConfig))
                {
                    // Audio output is optional: preserve gameplay and avoid retrying every frame.
                    m_audioInitializationFailedForSession = true;
                    return;
                }
            }
            ++m_audioSyncFrame;
            if (m_audioSyncFrame == 0) ++m_audioSyncFrame;

            world.ForEach<Scene::AudioSourceComponent>(
                [this, &world, safeDeltaSeconds](Scene::EntityId entityId, Scene::AudioSourceComponent& component)
                {
                    const auto* entity = world.FindEntity(entityId);
                    if (!entity || !entity->enabled) return;
                    const auto handle = world.GetHandle(entityId);
                    if (!handle) return;

                    Scene::WorldTransform worldTransform;
                    const bool hasTransform = world.GetWorldTransform(entityId, worldTransform);
                    for (auto sourceIt = component.sources.begin(); sourceIt != component.sources.end(); ++sourceIt)
                    {
                        const auto& source = *sourceIt;
                        if (source.sourceId.empty() || source.assetGuid.empty()) continue;
                        const bool duplicateSourceId = std::any_of(component.sources.begin(), sourceIt,
                            [&](const Scene::AudioSourceSettings& previous) { return previous.sourceId == source.sourceId; });
                        if (duplicateSourceId)
                        {
                            m_lastError = "Duplicate AudioSource sourceId on entity " + std::to_string(entityId) +
                                ": " + source.sourceId;
                            continue;
                        }
                        RuntimeAudioSourceKey key{handle.world, handle.id, handle.generation, source.sourceId};
                        auto [it, inserted] = m_runtimeAudioSources.try_emplace(key);
                        auto& state = it->second;
                        state.lastSeenFrame = m_audioSyncFrame;

                        const bool recreate = inserted ||
                            state.assetGuid != source.assetGuid ||
                            state.bus != source.bus ||
                            state.stream != source.stream ||
                            state.minDistance != source.minDistance ||
                            state.maxDistance != source.maxDistance;
                        if (recreate)
                        {
                            if (state.voice) (void)state.voice.Stop();
                            state.voice = {};
                            state.assetGuid = source.assetGuid;
                            state.bus = source.bus;
                            state.stream = source.stream;
                            state.spatialized = source.spatialized;
                            state.minDistance = source.minDistance;
                            state.maxDistance = source.maxDistance;
                            state.dopplerFactor = source.dopplerFactor;
                            state.priority = source.priority;
                            state.spatialBlend = source.spatialBlend;
                            state.failed = false;

                            const auto* asset = m_project.IsOpen() ? m_assets.FindById(source.assetGuid) : nullptr;
                            if (!asset || asset->type != Project::AssetType::Audio)
                            {
                                state.failed = true;
                                m_lastError = "Runtime audio source references a missing or non-audio asset: " + source.assetGuid;
                            }
                            else
                            {
                                if (source.bus != "Master")
                                    (void)m_audio.CreateBus(Audio::AudioBusConfig{source.bus, "Master", 1.0f});

                                Audio::AudioPlaybackOptions options;
                                options.bus = source.bus;
                                options.volume = source.volume;
                                options.pitch = source.pitch;
                                options.looping = source.looping;
                                options.stream = source.stream;
                                options.spatialized = source.spatialized;
                                options.minDistance = source.minDistance;
                                options.maxDistance = source.maxDistance;
                                options.dopplerFactor = source.dopplerFactor;
                                options.priority = source.priority;
                                options.spatialBlend = source.spatialBlend;
                                options.position = RuntimeAudioWorldPosition(worldTransform, hasTransform, source.localPosition);
                                state.voice = m_audio.PlayFile(m_project.GetRootDirectory() / asset->relativePath, options);
                                state.failed = !static_cast<bool>(state.voice);
                                if (!state.failed && !source.playOnAwake) (void)state.voice.Pause();
                                if (state.failed) m_lastError = m_audio.GetLastError();
                                else
                                {
                                    state.lastPosition = options.position;
                                    state.lastVelocity = {0.0f, 0.0f, 0.0f};
                                    state.hasPosition = true;
                                    state.hasDirection = false;
                                }
                            }
                        }

                        if (!state.failed && state.voice)
                        {
                            if (state.volume != source.volume) (void)state.voice.SetVolume(source.volume);
                            if (state.pitch != source.pitch) (void)state.voice.SetPitch(source.pitch);
                            if (state.looping != source.looping) (void)state.voice.SetLooping(source.looping);
                            if (state.dopplerFactor != source.dopplerFactor) (void)state.voice.SetDopplerFactor(source.dopplerFactor);
                            if (state.spatialBlend != source.spatialBlend) (void)state.voice.SetSpatialBlend(source.spatialBlend);
                            if (state.priority != source.priority) (void)state.voice.SetPriority(source.priority);
                            if (source.spatialBlend > 0.0f)
                            {
                                const auto position = RuntimeAudioWorldPosition(
                                    worldTransform, hasTransform, source.localPosition);
                                const auto direction = RuntimeAudioWorldDirection(worldTransform, hasTransform);
                                if (!state.hasPosition || position != state.lastPosition)
                                {
                                    if (state.voice.SetPosition(position))
                                    {
                                        if (state.hasPosition && safeDeltaSeconds > 0.0f)
                                        {
                                            const std::array<float, 3> displacement{
                                                position[0] - state.lastPosition[0],
                                                position[1] - state.lastPosition[1],
                                                position[2] - state.lastPosition[2]};
                                            const float distanceSquared =
                                                displacement[0] * displacement[0] +
                                                displacement[1] * displacement[1] +
                                                displacement[2] * displacement[2];
                                            // A discontinuous relocation is a teleport, not
                                            // physical travel; suppress its Doppler impulse.
                                            const float teleportLimit = (std::max)(source.maxDistance * 4.0f, 100.0f);
                                            if (std::isfinite(distanceSquared) &&
                                                distanceSquared <= teleportLimit * teleportLimit)
                                            {
                                                state.lastVelocity = {
                                                    displacement[0] / safeDeltaSeconds,
                                                    displacement[1] / safeDeltaSeconds,
                                                    displacement[2] / safeDeltaSeconds};
                                            }
                                            else
                                            {
                                                state.lastVelocity = {0.0f, 0.0f, 0.0f};
                                            }
                                        }
                                        else
                                        {
                                            state.lastVelocity = {0.0f, 0.0f, 0.0f};
                                        }
                                        (void)state.voice.SetVelocity(state.lastVelocity);
                                        state.lastPosition = position;
                                        state.hasPosition = true;
                                    }
                                }
                                else
                                {
                                    // A stationary source has zero velocity; do not retain
                                    // the previous frame's Doppler velocity indefinitely.
                                    if (state.lastVelocity != std::array<float, 3>{0.0f, 0.0f, 0.0f})
                                    {
                                        state.lastVelocity = {0.0f, 0.0f, 0.0f};
                                        (void)state.voice.SetVelocity(state.lastVelocity);
                                    }
                                }

                                if (!state.hasDirection || direction != state.lastDirection)
                                {
                                    if (state.voice.SetDirection(direction))
                                    {
                                        state.lastDirection = direction;
                                        state.hasDirection = true;
                                    }
                                }
                            }
                        }
                        state.volume = source.volume;
                        state.pitch = source.pitch;
                        state.looping = source.looping;
                        state.dopplerFactor = source.dopplerFactor;
                        state.priority = source.priority;
                        state.spatialBlend = source.spatialBlend;
                        state.dopplerFactor = source.dopplerFactor;
                        state.priority = source.priority;
                    }
                });

            for (auto it = m_runtimeAudioSources.begin(); it != m_runtimeAudioSources.end();)
            {
                if (it->second.lastSeenFrame != m_audioSyncFrame)
                {
                    if (it->second.voice) (void)it->second.voice.Stop();
                    it = m_runtimeAudioSources.erase(it);
                }
                else ++it;
            }
        }

        static std::array<float, 3> RuntimeAudioWorldPosition(
            const Scene::WorldTransform& transform, bool hasTransform,
            const std::array<float, 3>& localPosition) noexcept
        {
            if (!hasTransform) return localPosition;
            const auto& m = transform.matrix;
            return {
                m[0] * localPosition[0] + m[1] * localPosition[1] + m[2] * localPosition[2] + m[3],
                m[4] * localPosition[0] + m[5] * localPosition[1] + m[6] * localPosition[2] + m[7],
                m[8] * localPosition[0] + m[9] * localPosition[1] + m[10] * localPosition[2] + m[11]
            };
        }

        static std::array<float, 3> RuntimeAudioWorldDirection(
            const Scene::WorldTransform& transform, bool hasTransform) noexcept
        {
            if (!hasTransform) return {0.0f, 0.0f, -1.0f};
            const auto& m = transform.matrix;
            // GPlatform's local forward axis is -Z. Use the transformed basis,
            // then normalize to remove scale from the orientation vector.
            std::array<float, 3> direction{-m[2], -m[6], -m[10]};
            const float lengthSquared = direction[0] * direction[0] +
                direction[1] * direction[1] + direction[2] * direction[2];
            if (!std::isfinite(lengthSquared) || lengthSquared <= 1.0e-12f)
                return {0.0f, 0.0f, -1.0f};
            const float inverseLength = 1.0f / std::sqrt(lengthSquared);
            for (float& value : direction) value *= inverseLength;
            return direction;
        }

        void ReleaseRuntimeAudioSources() noexcept
        {
            for (auto& item : m_runtimeAudioSources)
                if (item.second.voice) (void)item.second.voice.Stop();
            m_runtimeAudioSources.clear();
        }

        void SetState(GameRuntimeState next) noexcept
        {
            const auto previous = m_stateMachine.Current();
            if (previous == next) return;
            try
            {
                std::string transitionError;
                if (!m_stateMachine.TryTransition(next, &transitionError))
                {
                    m_lastError = "Rejected illegal runtime state transition.";
                    return;
                }
            }
            catch (...)
            {
                m_lastError = "Runtime state transition could not be recorded.";
                return;
            }
            try { m_events.Publish(GameRuntimeStateChangedEvent{previous, next}); }
            catch (...) { /* Observers must not break runtime lifecycle transitions. */ }
        }

        [[nodiscard]] bool Fail(std::string message)
        {
            m_lastError = std::move(message);
            return false;
        }

        Core::StateMachine<GameRuntimeState> m_stateMachine{GameRuntimeState::Uninitialized, {
            {GameRuntimeState::Uninitialized, GameRuntimeState::Initializing},
            {GameRuntimeState::Initializing, GameRuntimeState::Ready},
            {GameRuntimeState::Initializing, GameRuntimeState::Uninitialized},
            {GameRuntimeState::Ready, GameRuntimeState::SceneLoaded},
            {GameRuntimeState::Ready, GameRuntimeState::Playing},
            {GameRuntimeState::Ready, GameRuntimeState::ShuttingDown},
            {GameRuntimeState::SceneLoaded, GameRuntimeState::Playing},
            {GameRuntimeState::SceneLoaded, GameRuntimeState::ShuttingDown},
            {GameRuntimeState::Playing, GameRuntimeState::SceneLoaded},
            {GameRuntimeState::Playing, GameRuntimeState::Ready},
            {GameRuntimeState::ShuttingDown, GameRuntimeState::Uninitialized}
        }};
        Core::EventBus m_events;
        Core::JobSystem m_jobs;
        Core::RuntimeTaskCoordinator m_tasks;
        Core::Configuration m_configuration;
        std::filesystem::path m_configurationPath;
        Project::ProjectManager m_project;
        Project::AssetRegistry m_assets;
        Core::ResourceManager m_resources;
        Audio::AudioEngine m_audio;
        Audio::AudioEngineConfig m_audioConfig{};
        bool m_audioInitializationFailedForSession = false;
        std::unordered_map<RuntimeAudioSourceKey, RuntimeAudioSourceState, RuntimeAudioSourceKeyHash> m_runtimeAudioSources;
        std::uint64_t m_audioSyncFrame = 0;
        std::unique_ptr<Scene::Scene> m_loadedScene;
        std::filesystem::path m_loadedScenePath;
        GameSessionController m_session;
        Input::InputSystem* m_activeInput = nullptr;
        std::string m_lastError;
        std::uint64_t m_assetRevision = 0;
    };
}
