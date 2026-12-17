#pragma once

#include "GPlatform/Project/AssetRegistry.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <stop_token>
#include <string>
#include <vector>

namespace GPlatform::Project
{
    enum class DependencyAnalysisStatus : std::uint8_t
    {
        Succeeded,
        Failed,
        Cancelled
    };

    enum class DependencyDiagnosticSeverity : std::uint8_t
    {
        Info,
        Warning,
        Error
    };

    enum class DependencyDiagnosticCode : std::uint16_t
    {
        InvalidProjectRoot,
        InvalidAssetId,
        DuplicateAssetId,
        InvalidAssetPath,
        DuplicateAssetPath,
        MissingRootAsset,
        MissingDependency,
        UnsafeReference,
        UnsupportedFormat,
        ExtractorFailure,
        CycleDetected,
        ResourceLimitExceeded,
        Cancelled
    };

    struct DependencyAnalysisOptions
    {
        std::size_t maxAssets = 100000;
        std::size_t maxEdges = 500000;
        std::size_t maxDepth = 4096;
        std::size_t maxReferencesPerAsset = 100000;
        std::size_t maxTotalReferences = 1000000;
        std::chrono::milliseconds maxDuration{30000};
    };

    struct DependencyDiagnostic
    {
        DependencyDiagnosticSeverity severity = DependencyDiagnosticSeverity::Error;
        DependencyDiagnosticCode code = DependencyDiagnosticCode::ExtractorFailure;
        std::string assetId;
        std::filesystem::path ownerPath;
        std::string sourceReference;
        std::filesystem::path resolvedPath;
        std::string message;
    };

    struct DependencyEdge
    {
        std::string fromAssetId;
        std::string toAssetId;
        std::filesystem::path sourcePath;
        std::string sourceReference;
    };

    struct DependencyAnalysisMetrics
    {
        std::size_t registeredAssets = 0;
        std::size_t visitedAssets = 0;
        std::size_t uniqueEdges = 0;
        std::size_t referencesExamined = 0;
        std::uint64_t bytesRead = 0;
        std::chrono::milliseconds elapsed{0};
    };

    struct DependencyAnalysisRequest
    {
        std::filesystem::path projectRoot;
        std::vector<AssetRecord> assets;
        std::vector<std::string> rootAssetIds;
        DependencyAnalysisOptions options;
        std::stop_token cancellation;
    };

    struct DependencyAnalysisResult
    {
        static constexpr std::uint32_t CurrentSchemaVersion = 1;
        std::uint32_t schemaVersion = CurrentSchemaVersion;
        DependencyAnalysisStatus status = DependencyAnalysisStatus::Failed;
        std::map<std::string, std::set<std::string>> graph;
        std::vector<std::string> reachableAssetIds;
        std::vector<DependencyEdge> edges;
        std::vector<DependencyDiagnostic> diagnostics;
        DependencyAnalysisMetrics metrics;

        [[nodiscard]] bool Succeeded() const noexcept
        {
            return status == DependencyAnalysisStatus::Succeeded;
        }
    };

    class DependencyExtractionService final
    {
    public:
        using DependencyGraph = std::map<std::string, std::set<std::string>>;
        using CancellationCheck = std::function<bool()>;

        // New API: roots are explicit and the returned result is published atomically.
        [[nodiscard]] DependencyAnalysisResult Analyze(const DependencyAnalysisRequest& request) const;

        // Compatibility adapter for existing consumers. The caller's graph is only
        // modified after a complete successful analysis.
        [[nodiscard]] bool Resolve(const std::filesystem::path& projectRoot,
            const std::vector<AssetRecord>& assets, DependencyGraph& graph,
            const CancellationCheck& cancelled, std::string& error) const;
    };
}
