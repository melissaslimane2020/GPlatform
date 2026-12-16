#include "GPlatform/Project/DependencyExtractionService.hpp"
#include "GPlatform/Project/DependencyExtractorRegistry.hpp"
#include <functional>
#include <unordered_map>
namespace GPlatform::Project
{
    namespace
    {
        std::string Utf8Path(const std::filesystem::path& path)
        {
            const auto value = path.generic_u8string();
            return {reinterpret_cast<const char*>(value.data()), value.size()};
        }
    }
    bool DependencyExtractionService::Resolve(const std::filesystem::path& projectRoot,
        const std::vector<AssetRecord>& assets, DependencyGraph& graph,
        const CancellationCheck& cancelled, std::string& error) const
    {
        error.clear();
        std::unordered_map<std::string, const AssetRecord*> byId;
        std::unordered_map<std::wstring, const AssetRecord*> byPath;
        for (const auto& asset : assets)
        {
            if (asset.id.empty() || !byId.emplace(asset.id, &asset).second)
            { error = "Asset registry contains an empty or duplicate asset GUID"; return false; }
            byPath.emplace(asset.relativePath.lexically_normal().generic_wstring(), &asset);
        }
        DependencyExtractorRegistry extractors;
        enum class Visit : unsigned char { Unvisited, Visiting, Visited };
        std::unordered_map<std::string, Visit> visits;
        std::function<bool(const std::string&)> resolve = [&](const std::string& id)
        {
            if (cancelled && cancelled()) { error = "Export cancelled"; return false; }
            const auto state = visits[id];
            if (state == Visit::Visiting) { error = "Dependency cycle detected at asset GUID: " + id; return false; }
            if (state == Visit::Visited) return true;
            const auto assetIt = byId.find(id);
            if (assetIt == byId.end()) { error = "Dependency graph references a missing asset GUID: " + id; return false; }
            visits[id] = Visit::Visiting;
            std::vector<AssetDependencyReference> references;
            std::string extractionError;
            const auto assetPath = projectRoot / assetIt->second->relativePath;
            if (!extractors.Extract(projectRoot, assetIt->second->type, assetPath, references, extractionError))
            {
                error = extractionError.empty()
                    ? "Dependency extraction failed for " + Utf8Path(assetIt->second->relativePath)
                    : extractionError;
                return false;
            }
            for (const auto& reference : references)
            {
                const auto normalized = reference.relativePath.lexically_normal();
                const auto target = byPath.find(normalized.generic_wstring());
                if (target == byPath.end())
                {
                    error = "Missing nested dependency '" + reference.source +
                        "' referenced by " + Utf8Path(assetIt->second->relativePath);
                    return false;
                }
                graph[id].insert(target->second->id);
                graph.try_emplace(target->second->id);
                if (!resolve(target->second->id)) return false;
            }
            visits[id] = Visit::Visited;
            return true;
        };
        std::vector<std::string> roots;
        for (const auto& [owner, dependencies] : graph)
            if (owner.starts_with("scene:") || owner.starts_with("timeline:"))
                roots.insert(roots.end(), dependencies.begin(), dependencies.end());
        for (const auto& id : roots) if (!resolve(id)) return false;
        return true;
    }
}
