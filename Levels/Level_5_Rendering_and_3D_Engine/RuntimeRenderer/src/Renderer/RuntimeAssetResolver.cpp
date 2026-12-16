#include "GPlatform/Renderer/RuntimeAssetResolver.hpp"

namespace GPlatform::Renderer
{
    bool RuntimeAssetResolver::Synchronize(Runtime::GameRuntime& runtime,
        const Scene::Scene* scene, D3D11SceneRenderer& renderer) noexcept
    {
        try
        {
            const auto projectRoot = runtime.GetProject().IsOpen()
                ? runtime.GetProject().GetRootDirectory() : std::filesystem::path{};
            const auto runtimeRevision = runtime.GetAssetRevision();
            if (projectRoot != m_projectRoot || runtimeRevision != m_runtimeRevision)
            {
                renderer.ClearModelAssets();
                m_loadedGuids.clear();
                m_failedGuids.clear();
                m_loadedMaterials.clear(); m_failedMaterials.clear();
                m_loadedTextures.clear(); m_failedTextures.clear();
                m_projectRoot = projectRoot;
                m_runtimeRevision = runtimeRevision;
            }

            std::unordered_set<std::string> referencedGuids, referencedMaterials, referencedTextures;
            if (scene)
            {
                for (const auto& entity : scene->world.GetEntities())
                {
                    if (!entity.enabled) continue;
                    const auto* model = scene->world.GetComponent<Scene::ModelComponent>(entity.id);
                    if (model && !model->assetGuid.empty()) referencedGuids.insert(model->assetGuid);
                    if (const auto* material = scene->world.GetComponent<Scene::MaterialComponent>(entity.id); material && !material->assetGuid.empty()) referencedMaterials.insert(material->assetGuid);
                    if (const auto* texture = scene->world.GetComponent<Scene::TextureComponent>(entity.id); texture && !texture->assetGuid.empty()) referencedTextures.insert(texture->assetGuid);
                }
            }

            for (auto it = m_loadedGuids.begin(); it != m_loadedGuids.end();)
            {
                if (referencedGuids.contains(*it)) { ++it; continue; }
                renderer.RemoveModelAsset(*it);
                it = m_loadedGuids.erase(it);
            }
            for (auto it = m_failedGuids.begin(); it != m_failedGuids.end();)
            {
                if (referencedGuids.contains(*it)) ++it;
                else it = m_failedGuids.erase(it);
            }

            const auto synchronizeSimpleAssets = [&](const auto& referenced, auto& loaded, auto& failed, auto load, auto set, auto remove)
            {
                for (auto it = loaded.begin(); it != loaded.end();)
                    if (!referenced.contains(*it)) { remove(*it); it = loaded.erase(it); } else ++it;
                for (auto it = failed.begin(); it != failed.end();)
                    if (!referenced.contains(*it)) it = failed.erase(it); else ++it;
                bool resolved = true;
                for (const auto& guid : referenced)
                {
                    if (loaded.contains(guid)) continue;
                    if (failed.contains(guid)) { resolved = false; continue; }
                    auto asset = load(guid);
                    if (asset && set(guid, std::move(asset))) loaded.insert(guid);
                    else { failed.insert(guid); resolved = false; }
                }
                return resolved;
            };
            const bool materialsResolved = synchronizeSimpleAssets(referencedMaterials, m_loadedMaterials, m_failedMaterials,
                [&](const std::string& id) { return runtime.LoadMaterialAsset(id); },
                [&](const std::string& id, auto asset) { return renderer.SetMaterialAsset(id, std::move(asset)); },
                [&](const std::string& id) { renderer.RemoveMaterialAsset(id); });
            const bool texturesResolved = synchronizeSimpleAssets(referencedTextures, m_loadedTextures, m_failedTextures,
                [&](const std::string& id) { return runtime.LoadTextureAsset(id); },
                [&](const std::string& id, auto asset) { return renderer.SetTextureAsset(id, std::move(asset)); },
                [&](const std::string& id) { renderer.RemoveTextureAsset(id); });
            bool allResolved = materialsResolved && texturesResolved;
            for (const auto& guid : referencedGuids)
            {
                if (m_loadedGuids.contains(guid)) continue;
                if (m_failedGuids.contains(guid)) { allResolved = false; continue; }

                auto mesh = runtime.LoadModelAsset(guid);
                if (mesh && renderer.SetModelAsset(guid, std::move(mesh)))
                    m_loadedGuids.insert(guid);
                else
                {
                    m_failedGuids.insert(guid);
                    allResolved = false;
                }
            }
            return allResolved;
        }
        catch (...)
        {
            return false;
        }
    }

    void RuntimeAssetResolver::Reset(D3D11SceneRenderer& renderer) noexcept
    {
        renderer.ClearModelAssets();
        m_loadedGuids.clear();
        m_failedGuids.clear();
        m_loadedMaterials.clear(); m_failedMaterials.clear();
        m_loadedTextures.clear(); m_failedTextures.clear();
        m_projectRoot.clear();
        m_runtimeRevision = 0;
    }
}
