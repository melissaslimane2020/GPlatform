#include "GPlatform/Renderer/RuntimeAssetResolver.hpp"
#include "GPlatform/Renderer/SnapshotAssetLoader.hpp"

namespace GPlatform::Renderer
{
    std::string RuntimeAssetResolver::RequestKey(
        Resources::SnapshotAssetKind kind, const std::string& assetId, const std::string& variant)
    {
        const char prefix = kind == Resources::SnapshotAssetKind::Mesh ? 'M' :
            (kind == Resources::SnapshotAssetKind::Material ? 'A' : 'T');
        return std::string(1, prefix) + ':' + assetId + ':' + variant;
    }

    bool RuntimeAssetResolver::Synchronize(Runtime::GameRuntime& runtime,
        const Scene::Scene* scene, D3D11SceneRenderer& renderer) noexcept
    {
        try
        {
            auto snapshot = runtime.CaptureAssetSnapshot();
            if (!snapshot.Valid())
            {
                if (m_hasSnapshot) Reset(renderer);
                return true;
            }

            const auto generation = snapshot.registry->generation;
            const bool changed = !m_hasSnapshot ||
                snapshot.projectRoot != m_projectRoot ||
                snapshot.runtimeRevision != m_runtimeRevision ||
                generation != m_registryGeneration;
            if (changed)
            {
                if (m_hasSnapshot)
                {
                    ++m_projectEpoch;
                    if (m_projectEpoch == 0) ++m_projectEpoch;
                    (void)m_cache.SetProjectEpoch(m_projectEpoch);
                }
                renderer.ClearModelAssets();
                m_pending.clear();
                m_leases.clear();
                m_modelDependencies.clear();
                m_materialDependencies.clear();
                m_dependencyPending.clear();
                m_dependencyLeases.clear();
                m_dependencyPublished.clear();
                m_dependencyFailed.clear();
                m_loadedModels.clear(); m_failedModels.clear();
                m_loadedMaterials.clear(); m_failedMaterials.clear();
                m_loadedTextures.clear(); m_failedTextures.clear();
                m_projectRoot = snapshot.projectRoot;
                m_runtimeRevision = snapshot.runtimeRevision;
                m_registryGeneration = generation;
                m_hasSnapshot = true;
            }

            std::unordered_set<std::string> models, materials, textures;
            if (scene)
            {
                for (const auto& entity : scene->world.GetEntities())
                {
                    if (!entity.enabled) continue;
                    if (const auto* component = scene->world.GetComponent<Scene::ModelComponent>(entity.id);
                        component && !component->assetGuid.empty()) models.insert(component->assetGuid);
                    if (const auto* component = scene->world.GetComponent<Scene::MaterialComponent>(entity.id);
                        component && !component->assetGuid.empty()) materials.insert(component->assetGuid);
                    if (const auto* component = scene->world.GetComponent<Scene::TextureComponent>(entity.id);
                        component && !component->assetGuid.empty()) textures.insert(component->assetGuid);
                }
            }

            const auto prune = [&](const auto& referenced, auto& loaded, auto& failed,
                Resources::SnapshotAssetKind kind, auto remove)
            {
                for (auto it = loaded.begin(); it != loaded.end();)
                {
                    if (referenced.contains(*it)) { ++it; continue; }
                    remove(*it);
                    it = loaded.erase(it);
                }
                for (auto it = failed.begin(); it != failed.end();)
                    if (referenced.contains(*it)) ++it; else it = failed.erase(it);
                const char kindPrefix = kind == Resources::SnapshotAssetKind::Mesh ? 'M' :
                    (kind == Resources::SnapshotAssetKind::Material ? 'A' : 'T');
                const std::string prefix = std::string(1, kindPrefix) + ':';
                const auto isUnreferencedKey = [&](const std::string& key)
                {
                    if (!key.starts_with(prefix)) return false;
                    const auto suffix = key.substr(prefix.size());
                    const auto variantSeparator = suffix.find(':');
                    const auto assetId = suffix.substr(0, variantSeparator);
                    return !referenced.contains(assetId);
                };
                for (auto it = m_pending.begin(); it != m_pending.end();)
                    if (isUnreferencedKey(it->first)) it = m_pending.erase(it);
                    else ++it;
                for (auto it = m_leases.begin(); it != m_leases.end();)
                    if (isUnreferencedKey(it->first)) it = m_leases.erase(it);
                    else ++it;
            };
            std::unordered_set<std::string> retainedDependencyKeys;
            for (const auto& modelId : models)
            {
                const auto graph = m_modelDependencies.find(modelId);
                if (graph != m_modelDependencies.end())
                    for (const auto& dependency : graph->second.nodes)
                        retainedDependencyKeys.insert(RequestKey(
                            dependency.kind, dependency.assetId, dependency.variant));
            }
            for (const auto& materialId : materials)
            {
                const auto graph = m_materialDependencies.find(materialId);
                if (graph != m_materialDependencies.end())
                    for (const auto& dependency : graph->second.nodes)
                        retainedDependencyKeys.insert(RequestKey(
                            dependency.kind, dependency.assetId, dependency.variant));
            }

            prune(models, m_loadedModels, m_failedModels, Resources::SnapshotAssetKind::Mesh,
                [&](const std::string& id) { renderer.RemoveModelAsset(id); });
            prune(materials, m_loadedMaterials, m_failedMaterials, Resources::SnapshotAssetKind::Material,
                [&](const std::string& id) { renderer.RemoveMaterialAsset(id); });
            prune(textures, m_loadedTextures, m_failedTextures, Resources::SnapshotAssetKind::Texture,
                [&](const std::string& id)
                {
                    if (!retainedDependencyKeys.contains(RequestKey(Resources::SnapshotAssetKind::Texture, id)))
                        renderer.RemoveTextureAsset(id);
                });

            for (auto it = m_modelDependencies.begin(); it != m_modelDependencies.end();)
            {
                if (models.contains(it->first)) { ++it; continue; }
                m_dependencyLeases.erase(RequestKey(Resources::SnapshotAssetKind::Mesh, it->first));
                it = m_modelDependencies.erase(it);
            }
            for (auto it = m_materialDependencies.begin(); it != m_materialDependencies.end();)
            {
                if (materials.contains(it->first)) { ++it; continue; }
                m_dependencyLeases.erase(RequestKey(Resources::SnapshotAssetKind::Material, it->first));
                it = m_materialDependencies.erase(it);
            }

            bool allResolved = true;
            const auto synchronizeKind = [&](const auto& referenced, auto& loaded, auto& failed,
                Resources::SnapshotAssetKind kind, Resources::ResourceKind cacheKind, auto publish)
            {
                for (const auto& assetId : referenced)
                {
                    const auto keyText = RequestKey(kind, assetId);
                    if (loaded.contains(assetId) || failed.contains(assetId)) continue;
                    auto pending = m_pending.find(keyText);
                    if (pending == m_pending.end())
                    {
                        const auto* record = snapshot.registry->FindById(assetId);
                        if (!record)
                        {
                            failed.insert(assetId);
                            allResolved = false;
                            continue;
                        }
                        Resources::ResourceKey key;
                        key.assetId = assetId;
                        key.assetRevision = generation;
                        key.importerVersion = 1;
                        key.projectEpoch = m_projectEpoch;
                        key.kind = cacheKind;
                        const auto immutableRegistry = snapshot.registry;
                        const auto root = snapshot.projectRoot;
                        const auto estimatedBytes = static_cast<std::uint64_t>(record->sizeBytes);
                        auto request = m_cache.Request(std::move(key), estimatedBytes,
                            [immutableRegistry, root, assetId, kind](std::stop_token stop)
                                -> std::shared_ptr<const void>
                            {
                                return Resources::SnapshotAssetLoader::Load(
                                    immutableRegistry, root, assetId, kind, stop);
                            });
                        pending = m_pending.emplace(keyText, std::move(request)).first;
                    }

                    const auto status = pending->second.TryStatus();
                    if (!status)
                    {
                        allResolved = false;
                        continue;
                    }
                    if (!status->Succeeded())
                    {
                        failed.insert(assetId);
                        m_pending.erase(pending);
                        allResolved = false;
                        continue;
                    }
                    const auto lease = pending->second.TryAcquire();
                    const auto payload = lease.As<Resources::SnapshotLoadedAsset>();
                    if (!payload || !publish(assetId, *payload))
                    {
                        failed.insert(assetId);
                        allResolved = false;
                    }
                    else
                    {
                        m_leases[keyText] = lease;
                        loaded.insert(assetId);
                    }
                    m_pending.erase(pending);
                }
            };

            synchronizeKind(models, m_loadedModels, m_failedModels,
                Resources::SnapshotAssetKind::Mesh, Resources::ResourceKind::Mesh,
                [&](const std::string& id, const Resources::SnapshotLoadedAsset& asset)
                {
                    const auto* value = std::get_if<std::shared_ptr<const Project::MeshAsset>>(&asset.value);
                    if (!value || !*value) return false;
                    if (!asset.dependencies.Valid()) return false;
                    m_modelDependencies.insert_or_assign(id, asset.dependencies);
                    return renderer.SetModelAsset(id, *value);
                });

            synchronizeKind(materials, m_loadedMaterials, m_failedMaterials,
                Resources::SnapshotAssetKind::Material, Resources::ResourceKind::Material,
                [&](const std::string& id, const Resources::SnapshotLoadedAsset& asset)
                {
                    const auto* value = std::get_if<std::shared_ptr<const Project::MaterialDefinition>>(&asset.value);
                    if (!value || !*value || !asset.dependencies.Valid()) return false;
                    m_materialDependencies.insert_or_assign(id, asset.dependencies);
                    return renderer.SetMaterialAsset(id, *value);
                });

            std::unordered_set<std::string> activeDependencyKeys = retainedDependencyKeys;
            const auto processDependencyGraph = [&](const std::string& parentKey,
                const Resources::SnapshotAssetDependencyGraph& graph)
            {
                auto& parentLeases = m_dependencyLeases[parentKey];
                for (const auto& dependency : graph.nodes)
                {
                    const auto dependencyKey = RequestKey(dependency.kind, dependency.assetId, dependency.variant);
                    activeDependencyKeys.insert(dependencyKey);
                    if (parentLeases.contains(dependencyKey)) continue;
                    if (m_dependencyFailed.contains(dependencyKey))
                    {
                        allResolved = false;
                        continue;
                    }

                    auto pending = m_dependencyPending.find(dependencyKey);
                    if (pending == m_dependencyPending.end())
                    {
                        Resources::ResourceKey key;
                        key.assetId = dependency.assetId;
                        key.assetRevision = dependency.assetRevision;
                        key.importerVersion = 1;
                        key.projectEpoch = m_projectEpoch;
                        key.kind = dependency.kind == Resources::SnapshotAssetKind::Material
                            ? Resources::ResourceKind::Material : Resources::ResourceKind::Texture;
                        key.variant = dependency.variant;
                        const auto immutableRegistry = snapshot.registry;
                        const auto root = snapshot.projectRoot;
                        const auto assetId = dependency.assetId;
                        const auto kind = dependency.kind;
                        const auto variant = dependency.variant;
                        auto request = m_cache.Request(std::move(key), dependency.estimatedCpuBytes,
                            [immutableRegistry, root, assetId, kind, variant, dependency](std::stop_token stop)
                                -> std::shared_ptr<const void>
                            {
                                if (stop.stop_requested()) return {};
                                if (dependency.embeddedMaterial)
                                {
                                    auto loaded = std::make_shared<Resources::SnapshotLoadedAsset>();
                                    loaded->kind = Resources::SnapshotAssetKind::Material;
                                    loaded->value = dependency.embeddedMaterial;
                                    return std::static_pointer_cast<const void>(std::move(loaded));
                                }
                                if (dependency.embeddedTexture)
                                {
                                    auto loaded = std::make_shared<Resources::SnapshotLoadedAsset>();
                                    loaded->kind = Resources::SnapshotAssetKind::Texture;
                                    loaded->value = dependency.embeddedTexture;
                                    return std::static_pointer_cast<const void>(std::move(loaded));
                                }
                                return Resources::SnapshotAssetLoader::Load(
                                    immutableRegistry, root, assetId, kind, stop, {}, variant);
                            });
                        pending = m_dependencyPending.emplace(dependencyKey, std::move(request)).first;
                    }

                    const auto status = pending->second.TryStatus();
                    if (!status)
                    {
                        allResolved = false;
                        continue;
                    }
                    if (!status->Succeeded())
                    {
                        m_dependencyFailed.insert(dependencyKey);
                        m_dependencyPending.erase(pending);
                        allResolved = false;
                        continue;
                    }

                    const auto lease = pending->second.TryAcquire();
                    const auto payload = lease.As<Resources::SnapshotLoadedAsset>();
                    bool published = payload && static_cast<bool>(lease);
                    if (published && !m_dependencyPublished.contains(dependencyKey))
                    {
                        if (dependency.kind == Resources::SnapshotAssetKind::Material)
                        {
                            const auto* value = std::get_if<std::shared_ptr<const Project::MaterialDefinition>>(&payload->value);
                            const auto materialKey = dependency.variant.empty() ? dependency.assetId
                                : dependency.assetId + '#' + dependency.variant;
                            published = value && *value && renderer.SetMaterialAsset(materialKey, *value);
                        }
                        else if (dependency.kind == Resources::SnapshotAssetKind::Texture)
                        {
                            const auto* value = std::get_if<std::shared_ptr<const Project::TextureAsset>>(&payload->value);
                            published = value && *value && renderer.SetTextureAsset(dependency.assetId, *value);
                        }
                        else published = false;

                        if (published)
                            m_dependencyPublished.emplace(dependencyKey, dependency);
                    }
                    if (published)
                        parentLeases.emplace(dependencyKey, lease);
                    else
                    {
                        m_dependencyFailed.insert(dependencyKey);
                        allResolved = false;
                    }
                    m_dependencyPending.erase(pending);
                }
            };

            for (const auto& modelId : models)
            {
                const auto graphIt = m_modelDependencies.find(modelId);
                if (graphIt != m_modelDependencies.end())
                    processDependencyGraph(RequestKey(Resources::SnapshotAssetKind::Mesh, modelId), graphIt->second);
            }
            for (const auto& materialId : materials)
            {
                const auto graphIt = m_materialDependencies.find(materialId);
                if (graphIt != m_materialDependencies.end())
                    processDependencyGraph(RequestKey(Resources::SnapshotAssetKind::Material, materialId), graphIt->second);
            }

            for (auto it = m_dependencyPending.begin(); it != m_dependencyPending.end();)
                if (!activeDependencyKeys.contains(it->first)) it = m_dependencyPending.erase(it);
                else ++it;

            for (auto it = m_dependencyFailed.begin(); it != m_dependencyFailed.end();)
                if (!activeDependencyKeys.contains(*it)) it = m_dependencyFailed.erase(it);
                else ++it;

            for (auto it = m_dependencyPublished.begin(); it != m_dependencyPublished.end();)
            {
                const auto& dependency = it->second;
                const bool directlyReferenced =
                    dependency.kind == Resources::SnapshotAssetKind::Material
                        ? (dependency.variant.empty() && materials.contains(dependency.assetId))
                        : textures.contains(dependency.assetId);
                if (activeDependencyKeys.contains(it->first) || directlyReferenced)
                {
                    ++it;
                    continue;
                }
                if (dependency.kind == Resources::SnapshotAssetKind::Material)
                    renderer.RemoveMaterialAsset(dependency.variant.empty() ? dependency.assetId
                        : dependency.assetId + '#' + dependency.variant);
                else if (dependency.kind == Resources::SnapshotAssetKind::Texture)
                    renderer.RemoveTextureAsset(dependency.assetId);
                it = m_dependencyPublished.erase(it);
            }

            synchronizeKind(textures, m_loadedTextures, m_failedTextures,
                Resources::SnapshotAssetKind::Texture, Resources::ResourceKind::Texture,
                [&](const std::string& id, const Resources::SnapshotLoadedAsset& asset)
                {
                    const auto* value = std::get_if<std::shared_ptr<const Project::TextureAsset>>(&asset.value);
                    return value && *value && renderer.SetTextureAsset(id, *value);
                });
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
        m_pending.clear();
        m_leases.clear();
        m_modelDependencies.clear();
        m_materialDependencies.clear();
        m_dependencyPending.clear();
        m_dependencyLeases.clear();
        m_dependencyPublished.clear();
        m_dependencyFailed.clear();
        m_loadedModels.clear(); m_failedModels.clear();
        m_loadedMaterials.clear(); m_failedMaterials.clear();
        m_loadedTextures.clear(); m_failedTextures.clear();
        m_projectRoot.clear();
        m_runtimeRevision = 0;
        m_registryGeneration = 0;
        if (m_hasSnapshot)
        {
            ++m_projectEpoch;
            if (m_projectEpoch == 0) ++m_projectEpoch;
            (void)m_cache.SetProjectEpoch(m_projectEpoch);
        }
        m_hasSnapshot = false;
    }
}
