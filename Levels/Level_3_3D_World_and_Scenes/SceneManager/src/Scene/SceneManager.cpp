#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Core/Guid.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Scene/TransactionalSceneStore.hpp"
#include "GPlatform/Scene/SceneRecoverySystem.hpp"
#include <new>
#include <utility>

namespace GPlatform::Scene
{
    SceneManager::ScenePtr SceneManager::AllocateScene()
    {
        void* storage = m_scenePool.allocate(sizeof(Scene), alignof(Scene));
        if (!storage) throw std::bad_alloc();
        return ScenePtr(new (storage) Scene{}, SceneDeleter{&m_scenePool});
    }

    SceneManager::SceneManager()
    {
        m_references.SetWorldResolver([this](const std::string& sceneId) -> World* {
            if (m_current && m_current->id == sceneId) return &m_current->world;
            Scene* instance = m_instancing.GetInstance(sceneId);
            return instance ? &instance->world : nullptr;
        });
    }

    bool SceneManager::BeginEditorSandbox(std::string* error)
    {
        if (!m_current || m_state != SceneLifecycleState::Active)
        {
            if (error) *error = "Editor sandbox requires an active scene.";
            return false;
        }
        if (HasEditorSandbox())
        {
            if (error) *error = "An editor sandbox is already active.";
            return false;
        }
        std::string instanceId;
        if (!m_instancing.Instantiate(*m_current, instanceId, error)) return false;
        Scene* isolatedScene = m_instancing.GetInstance(instanceId);
        if (!isolatedScene)
        {
            (void)m_instancing.DestroyInstance(instanceId);
            if (error) *error = "The isolated scene instance could not be resolved.";
            return false;
        }
        isolatedScene->name = m_current->name;
        isolatedScene->dirty = false;
        m_editorSandboxId = std::move(instanceId);
        m_editorSandboxBaseSceneId = m_current->id;
        m_editorSandboxBaseGeneration = m_generation;
        m_editorSandboxBaseChangeCursor = m_current->world.GetChangeCursor();
        if (error) error->clear();
        return true;
    }

    Scene* SceneManager::GetEditorSandbox() noexcept
    {
        if (!HasEditorSandbox() || !m_current ||
            m_current->id != m_editorSandboxBaseSceneId ||
            m_generation != m_editorSandboxBaseGeneration ||
            m_current->world.GetChangeCursor() != m_editorSandboxBaseChangeCursor) return nullptr;
        return m_instancing.GetInstance(m_editorSandboxId);
    }

    const Scene* SceneManager::GetEditorSandbox() const noexcept
    {
        if (!HasEditorSandbox() || !m_current ||
            m_current->id != m_editorSandboxBaseSceneId ||
            m_generation != m_editorSandboxBaseGeneration ||
            m_current->world.GetChangeCursor() != m_editorSandboxBaseChangeCursor) return nullptr;
        return m_instancing.GetInstance(m_editorSandboxId);
    }

    bool SceneManager::CommitEditorSandbox(std::string* error)
    {
        Scene* sandbox = GetEditorSandbox();
        if (!sandbox)
        {
            if (error) *error = "Editor sandbox is missing or its source scene has changed.";
            return false;
        }
        Scene candidate = std::move(*sandbox);
        candidate.id = m_editorSandboxBaseSceneId;
        candidate.dirty = true;
        const std::string instanceId = m_editorSandboxId;
        m_editorSandboxId.clear();
        m_editorSandboxBaseSceneId.clear();
        m_editorSandboxBaseGeneration = 0;
        m_editorSandboxBaseChangeCursor = 0;
        (void)m_references.RemoveAllForScene(instanceId);
        (void)m_instancing.DestroyInstance(instanceId);
        if (!ReplaceCurrentScene(std::move(candidate)))
        {
            if (error) *error = "The isolated scene could not be committed.";
            return false;
        }
        if (error) error->clear();
        return true;
    }

    bool SceneManager::DiscardEditorSandbox() noexcept
    {
        if (!HasEditorSandbox()) return false;
        ClearEditorSandbox();
        return true;
    }

    void SceneManager::ClearEditorSandbox() noexcept
    {
        if (!m_editorSandboxId.empty())
        {
            (void)m_references.RemoveAllForScene(m_editorSandboxId);
            (void)m_instancing.DestroyInstance(m_editorSandboxId);
        }
        m_editorSandboxId.clear();
        m_editorSandboxBaseSceneId.clear();
        m_editorSandboxBaseGeneration = 0;
        m_editorSandboxBaseChangeCursor = 0;
    }

    void SceneManager::SetEventBus(Core::EventBus* events) noexcept
    {
        m_events = events;
        m_instancing.SetEventBus(events);
        BindCurrentScene();
    }

    void SceneManager::BindCurrentScene() noexcept
    {
        if (m_current) m_current->world.SetEventBus(m_events);
    }

    void SceneManager::Transition(SceneLifecycleState next, const char* reason) noexcept
    {
        const auto previous = m_state;
        m_state = next;
        if (!m_events) return;
        try
        {
            m_events->Publish(SceneLifecycleChangedEvent{
                previous, next, m_generation,
                m_current ? m_current->id : std::string{},
                std::string(reason ? reason : "")});
        }
        catch (...) {}
    }

    void SceneManager::RecordFailure(const char* reason, SceneLifecycleState restoreState) noexcept
    {
        m_lastError = reason ? reason : "Unknown scene lifecycle failure.";
        Transition(SceneLifecycleState::Failed, m_lastError.c_str());
        Transition(restoreState, "previous scene state restored after failure");
    }

    void SceneManager::PublishActivated() noexcept
    {
        if (m_events && m_current)
        {
            try { m_events->Publish(SceneActivatedEvent{m_current->id, m_current->name, m_currentPath}); }
            catch (...) {}
        }
    }

    void SceneManager::PublishClosed() noexcept
    {
        if (m_events && m_current)
        {
            try { m_events->Publish(SceneClosedEvent{m_current->id, m_current->name}); }
            catch (...) {}
        }
    }

    Scene& SceneManager::NewScene(std::wstring name)
    {
        ScenePtr next = AllocateScene();
        next->id = Core::NewGuid();
        next->name = std::move(name);
        Transition(SceneLifecycleState::Creating, "scene creation started");
        if (m_current)
        {
            Transition(SceneLifecycleState::Closing, "previous scene deactivation started");
            PublishClosed();
        }
        ClearEditorSandbox();
        if (m_current) (void)m_references.RemoveAllForScene(m_current->id);
        m_current = std::move(next);
        m_currentPath.clear();
        ++m_generation;
        m_lastError.clear();
        BindCurrentScene();
        Transition(SceneLifecycleState::Active, "new scene activated");
        PublishActivated();
        return *m_current;
    }

    bool SceneManager::OpenScene(const std::filesystem::path& path)
    {
        const auto restoreState = m_current ? SceneLifecycleState::Active : SceneLifecycleState::Empty;
        if (path.empty())
        {
            RecordFailure("Scene path is empty.", restoreState);
            return false;
        }

        Transition(SceneLifecycleState::Loading, "scene loading started");
        try
        {
            ScenePtr candidate = AllocateScene();
            if (!SceneSerializer::Load(*candidate, path))
            {
                RecordFailure("Scene file could not be loaded or failed validation.", restoreState);
                return false;
            }
            candidate->dirty = false;
            if (m_current)
            {
                Transition(SceneLifecycleState::Closing, "previous scene deactivation started");
                PublishClosed();
            }
            ClearEditorSandbox();
            if (m_current) (void)m_references.RemoveAllForScene(m_current->id);
            m_current = std::move(candidate);
            m_currentPath = path;
            ++m_generation;
            m_lastError.clear();
            BindCurrentScene();
            Transition(SceneLifecycleState::Active, "loaded scene activated");
            PublishActivated();
            return true;
        }
        catch (const std::exception& exception)
        {
            RecordFailure(exception.what(), restoreState);
            return false;
        }
        catch (...)
        {
            RecordFailure("Unknown error while loading scene.", restoreState);
            return false;
        }
    }

    void SceneManager::Close() noexcept
    {
        if (!m_current)
        {
            m_currentPath.clear();
            if (m_state != SceneLifecycleState::Empty)
                Transition(SceneLifecycleState::Empty, "scene manager is empty");
            return;
        }

        ClearEditorSandbox();
        Transition(SceneLifecycleState::Closing, "scene close started");
        PublishClosed();
        (void)m_references.RemoveAllForScene(m_current->id);
        m_current.reset();
        m_currentPath.clear();
        ++m_generation;
        m_lastError.clear();
        Transition(SceneLifecycleState::Empty, "scene closed and resources released");
    }

    bool SceneManager::SaveCurrentScene()
    {
        if (!m_current || m_currentPath.empty())
        {
            m_lastError = "Saving requires an active scene with a file path.";
            return false;
        }

        Transition(SceneLifecycleState::Saving, "scene save started");
        std::error_code recoveryError;
        if (std::filesystem::exists(m_currentPath, recoveryError) && !recoveryError)
        {
            const SceneRecoverySystem recovery;
            const auto checkpoint = recovery.CheckpointFile(m_currentPath);
            if (!checkpoint)
            {
                RecordFailure(checkpoint.error.c_str(), SceneLifecycleState::Active);
                return false;
            }
        }
        if (recoveryError)
        {
            RecordFailure("Could not inspect the existing scene file before saving.", SceneLifecycleState::Active);
            return false;
        }
        if (!TransactionalSceneStore{}.Save(*m_current, m_currentPath))
        {
            RecordFailure("Scene serialization or atomic file commit failed.", SceneLifecycleState::Active);
            return false;
        }
        m_current->dirty = false;
        m_lastError.clear();
        Transition(SceneLifecycleState::Active, "scene save committed");
        if (m_events)
        {
            try { m_events->Publish(SceneSavedEvent{m_current->id, m_currentPath}); }
            catch (...) {}
        }
        return true;
    }

    bool SceneManager::ReloadCurrentScene()
    {
        if (!m_current || m_currentPath.empty())
        {
            m_lastError = "Reload requires an active scene with a saved file path.";
            return false;
        }

        Transition(SceneLifecycleState::Loading, "scene reload started");
        try
        {
            ScenePtr candidate = AllocateScene();
            if (!SceneSerializer::Load(*candidate, m_currentPath))
            {
                RecordFailure("Saved scene could not be reloaded; current scene was preserved.",
                    SceneLifecycleState::Active);
                return false;
            }
            candidate->dirty = false;
            ClearEditorSandbox();
            Transition(SceneLifecycleState::Closing, "current scene deactivation before reload");
            PublishClosed();
            (void)m_references.RemoveAllForScene(m_current->id);
            m_current = std::move(candidate);
            ++m_generation;
            m_lastError.clear();
            BindCurrentScene();
            Transition(SceneLifecycleState::Active, "saved scene reloaded");
            PublishActivated();
            return true;
        }
        catch (const std::exception& exception)
        {
            RecordFailure(exception.what(), SceneLifecycleState::Active);
            return false;
        }
        catch (...)
        {
            RecordFailure("Unknown error while reloading scene.", SceneLifecycleState::Active);
            return false;
        }
    }

    bool SceneManager::RestoreCurrentSceneFrom(const std::filesystem::path& snapshotPath)
    {
        if (!m_current || snapshotPath.empty())
        {
            m_lastError = "Restore requires an active scene and a snapshot path.";
            return false;
        }
        Transition(SceneLifecycleState::Loading, "scene snapshot restore started");
        Scene candidate;
        if (!SceneSerializer::Load(candidate, snapshotPath))
        {
            RecordFailure("Scene snapshot could not be restored; current scene was preserved.",
                SceneLifecycleState::Active);
            return false;
        }
        return ReplaceCurrentScene(std::move(candidate));
    }

    bool SceneManager::ReplaceCurrentScene(Scene&& candidate)
    {
        if (!m_current || candidate.id.empty()) return false;
        ClearEditorSandbox();
        Transition(SceneLifecycleState::Closing, "current scene deactivation before replacement");
        PublishClosed();
        (void)m_references.RemoveAllForScene(m_current->id);
        candidate.dirty = true;
        *m_current = std::move(candidate);
        ++m_generation;
        m_lastError.clear();
        BindCurrentScene();
        Transition(SceneLifecycleState::Active, "active scene replaced");
        PublishActivated();
        return true;
    }

    bool SceneManager::ActivateLoadedScene(Scene&& candidate,
        const std::filesystem::path& path)
    {
        if (candidate.id.empty() || path.empty())
        {
            m_lastError = "Loaded scene activation requires a valid scene identity and path.";
            return false;
        }

        try
        {
            auto nextPath = path;
            ScenePtr next = AllocateScene();
            *next = std::move(candidate);
            next->dirty = false;

            ClearEditorSandbox();
            if (m_current)
            {
                Transition(SceneLifecycleState::Closing,
                    "previous scene deactivation before asynchronous activation");
                PublishClosed();
            }
            else
            {
                Transition(SceneLifecycleState::Loading,
                    "validated asynchronous scene is ready for activation");
            }

            if (m_current) (void)m_references.RemoveAllForScene(m_current->id);
            m_current = std::move(next);
            m_currentPath = std::move(nextPath);
            ++m_generation;
            m_lastError.clear();
            BindCurrentScene();
            Transition(SceneLifecycleState::Active, "asynchronously loaded scene activated");
            PublishActivated();
            return true;
        }
        catch (const std::exception& exception)
        {
            m_lastError = exception.what();
            return false;
        }
        catch (...)
        {
            m_lastError = "Unknown error while activating asynchronously loaded scene.";
            return false;
        }
    }

    bool SceneManager::SaveCurrentSceneAs(const std::filesystem::path& path)
    {
        if (!m_current || path.empty())
        {
            m_lastError = "Save As requires an active scene and a destination path.";
            return false;
        }

        Transition(SceneLifecycleState::Saving, "scene Save As started");
        std::error_code recoveryError;
        if (std::filesystem::exists(path, recoveryError) && !recoveryError)
        {
            const SceneRecoverySystem recovery;
            const auto checkpoint = recovery.CheckpointFile(path);
            if (!checkpoint)
            {
                RecordFailure(checkpoint.error.c_str(), SceneLifecycleState::Active);
                return false;
            }
        }
        if (recoveryError)
        {
            RecordFailure("Could not inspect the Save As destination before saving.", SceneLifecycleState::Active);
            return false;
        }
        if (!TransactionalSceneStore{}.Save(*m_current, path))
        {
            RecordFailure("Scene Save As serialization or atomic file commit failed.",
                SceneLifecycleState::Active);
            return false;
        }
        m_currentPath = path;
        m_current->dirty = false;
        m_lastError.clear();
        Transition(SceneLifecycleState::Active, "scene Save As committed");
        if (m_events)
        {
            try { m_events->Publish(SceneSavedEvent{m_current->id, m_currentPath}); }
            catch (...) {}
        }
        return true;
    }
}
