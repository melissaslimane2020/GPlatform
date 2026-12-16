#pragma once
#include "GPlatform/Project/AssetRegistry.hpp"
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
namespace GPlatform::Project
{
    class DependencyExtractionService final
    {
    public:
        using DependencyGraph = std::map<std::string, std::set<std::string>>;
        using CancellationCheck = std::function<bool()>;
        [[nodiscard]] bool Resolve(const std::filesystem::path& projectRoot,
            const std::vector<AssetRecord>& assets, DependencyGraph& graph,
            const CancellationCheck& cancelled, std::string& error) const;
    };
}
