#pragma once

#include "GPlatform/Renderer/D3D11SceneRenderer.hpp"
#include "GPlatform/Renderer/ResourceRuntimeCache.hpp"
#include "GPlatform/Renderer/SnapshotAssetDependencyGraph.hpp"
#include "GPlatform/Renderer/SnapshotAssetLoader.hpp"
#include "GPlatform/Runtime/Internal/GameRuntime.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace GPlatform::Renderer
{
    // Bridges immutable project snapshots to asynchronous CPU resource residency.
    // Synchronize is non-blocking: it only submits requests and publishes completed
    // CPU payloads to the renderer on the caller/render thread.
    class RuntimeAssetResolver final
    {
    public:
        [[nodiscard]] bool Synchronize(Runtime::GameRuntime& runtime,
            const Scene::Scene* scene, D3D11SceneRenderer& renderer) noexcept;
        void Reset(D3D11SceneRenderer& renderer) noexcept;
        [[nodiscard]] std::vector<std::string> DependencyAssetIds() const { std::unordered_set<std::string> unique; for (const auto& item : m_dependencyPublished) unique.insert(item.first); for (const auto& id : m_dependencyPending) unique.insert(id.first); for (const auto& id : m_dependencyFailed) unique.insert(id); std::vector<std::string> ids(unique.begin(), unique.end()); std::sort(ids.begin(), ids.end()); return ids; }
        [[nodiscard]] bool IsDependencyPending(const std::string& id) const noexcept { return m_dependencyPending.contains(id); }
        [[nodiscard]] bool IsDependencyFailed(const std::string& id) const noexcept { return m_dependencyFailed.contains(id); }

    private:
        [[nodiscard]] static std::string RequestKey(Resources::SnapshotAssetKind kind,
            const std::string& assetId, const std::string& variant = {});

        Resources::ResourceRuntimeCache m_cache;
        std::filesystem::path m_projectRoot;
        std::uint64_t m_runtimeRevision = 0;
        std::uint64_t m_registryGeneration = 0;
        std::uint64_t m_projectEpoch = 1;
        bool m_hasSnapshot = false;
        std::unordered_map<std::string, Resources::ResourceRequest> m_pending;
        std::unordered_map<std::string, Resources::ResourceLease> m_leases;
        std::unordered_map<std::string, Resources::SnapshotAssetDependencyGraph> m_modelDependencies;
        std::unordered_map<std::string, Resources::SnapshotAssetDependencyGraph> m_materialDependencies;
        std::unordered_map<std::string, Resources::ResourceRequest> m_dependencyPending;
        std::unordered_map<std::string, std::unordered_map<std::string, Resources::ResourceLease>> m_dependencyLeases;
        std::unordered_map<std::string, Resources::SnapshotDependencyNode> m_dependencyPublished;
        std::unordered_set<std::string> m_dependencyFailed;
        std::unordered_set<std::string> m_loadedModels, m_failedModels;
        std::unordered_set<std::string> m_loadedMaterials, m_failedMaterials;
        std::unordered_set<std::string> m_loadedTextures, m_failedTextures;
    };
}
