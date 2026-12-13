#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Core/Guid.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include <new>
#include <utility>

namespace GPlatform::Scene
{
    SceneManager::SceneManager() = default;

    void SceneManager::SetEventBus(Core::EventBus* events) noexcept
    {
        m_events = events;
        BindCurrentScene();
    }

    void SceneManager::BindCurrentScene() noexcept
    {
        if (m_current) m_current->world.SetEventBus(m_events);
    }

    void SceneManager::PublishActivated()
    {
        if (m_events && m_current)
            m_events->Publish(SceneActivatedEvent{m_current->id, m_current->name, m_currentPath});
    }

    Scene& SceneManager::NewScene(std::wstring name)
    {
        ScenePtr next(new (m_scenePool.Allocate()) Scene{}, SceneDeleter{&m_scenePool});
        next->id = Core::NewGuid();
        next->name = std::move(name);
        m_current = std::move(next);
        m_currentPath.clear();
        BindCurrentScene();
        PublishActivated();
        return *m_current;
    }

    bool SceneManager::OpenScene(const std::filesystem::path& path)
    {
        ScenePtr candidate(new (m_scenePool.Allocate()) Scene{}, SceneDeleter{&m_scenePool});
        if (!SceneSerializer::Load(*candidate, path)) return false;
        m_current = std::move(candidate);
        m_currentPath = path;
        BindCurrentScene();
        PublishActivated();
        return true;
    }

    void SceneManager::Close() noexcept
    {
        if (m_current && m_events)
        {
            try { m_events->Publish(SceneClosedEvent{m_current->id, m_current->name}); }
            catch (...) {}
        }
        m_current.reset();
        m_currentPath.clear();
    }

    bool SceneManager::SaveCurrentScene()
    {
        if (!m_current || m_currentPath.empty() || !SceneSerializer::Save(*m_current, m_currentPath)) return false;
        m_current->dirty = false;
        if (m_events) m_events->Publish(SceneSavedEvent{m_current->id, m_currentPath});
        return true;
    }

    bool SceneManager::RestoreCurrentSceneFrom(const std::filesystem::path& snapshotPath)
    {
        if (!m_current || snapshotPath.empty()) return false;
        Scene candidate;
        if (!SceneSerializer::Load(candidate, snapshotPath)) return false;
        return ReplaceCurrentScene(std::move(candidate));
    }

    bool SceneManager::ReplaceCurrentScene(Scene&& candidate)
    {
        if (!m_current || candidate.id.empty()) return false;
        candidate.dirty = true;
        *m_current = std::move(candidate);
        BindCurrentScene();
        try { PublishActivated(); }
        catch (...) {}
        return true;
    }

    bool SceneManager::SaveCurrentSceneAs(const std::filesystem::path& path)
    {
        if (!m_current || path.empty() || !SceneSerializer::Save(*m_current, path)) return false;
        m_currentPath = path;
        m_current->dirty = false;
        if (m_events) m_events->Publish(SceneSavedEvent{m_current->id, m_currentPath});
        return true;
    }
}
