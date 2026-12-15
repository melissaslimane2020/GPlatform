#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Core/Guid.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include <new>
#include <utility>

namespace GPlatform::Scene
{
    SceneManager::SceneManager()
    {
        m_references.SetWorldResolver([this](const std::string& sceneId) -> World* {
            if (m_current && m_current->id == sceneId) return &m_current->world;
            Scene* instance = m_instancing.GetInstance(sceneId);
            return instance ? &instance->world : nullptr;
        });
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
        ScenePtr next(new (m_scenePool.Allocate()) Scene{}, SceneDeleter{&m_scenePool});
        next->id = Core::NewGuid();
        next->name = std::move(name);
        Transition(SceneLifecycleState::Creating, "scene creation started");
        if (m_current)
        {
            Transition(SceneLifecycleState::Closing, "previous scene deactivation started");
            PublishClosed();
        }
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
            ScenePtr candidate(new (m_scenePool.Allocate()) Scene{}, SceneDeleter{&m_scenePool});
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

        Transition(SceneLifecycleState::Closing, "scene close started");
        PublishClosed();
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
        if (!SceneSerializer::Save(*m_current, m_currentPath))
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
            ScenePtr candidate(new (m_scenePool.Allocate()) Scene{}, SceneDeleter{&m_scenePool});
            if (!SceneSerializer::Load(*candidate, m_currentPath))
            {
                RecordFailure("Saved scene could not be reloaded; current scene was preserved.",
                    SceneLifecycleState::Active);
                return false;
            }
            candidate->dirty = false;
            Transition(SceneLifecycleState::Closing, "current scene deactivation before reload");
            PublishClosed();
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
        Transition(SceneLifecycleState::Closing, "current scene deactivation before replacement");
        PublishClosed();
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
            ScenePtr next(new (m_scenePool.Allocate()) Scene{}, SceneDeleter{&m_scenePool});
            *next = std::move(candidate);
            next->dirty = false;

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
        if (!SceneSerializer::Save(*m_current, path))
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
