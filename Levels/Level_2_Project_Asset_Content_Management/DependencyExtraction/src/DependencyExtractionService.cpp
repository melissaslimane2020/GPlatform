#include "GPlatform/Project/DependencyExtractionService.hpp"
#include "GPlatform/Project/DependencyExtractorRegistry.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <chrono>
#include <cctype>
#include <optional>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace GPlatform::Project
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        std::string Utf8Path(const std::filesystem::path& path)
        {
            const auto value = path.generic_u8string();
            return { reinterpret_cast<const char*>(value.data()), value.size() };
        }

        bool IsWithin(const std::filesystem::path& root, const std::filesystem::path& candidate)
        {
            const auto relative = candidate.lexically_relative(root);
            if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())
                return false;
            const auto first = *relative.begin();
            return first != std::filesystem::path("..");
        }

        std::string PathKey(const std::filesystem::path& path)
        {
            auto key = Utf8Path(path.lexically_normal());
#ifdef _WIN32
            std::transform(key.begin(), key.end(), key.begin(),
                [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
#endif
            return key;
        }

        DependencyDiagnostic MakeDiagnostic(DependencyDiagnosticCode code, std::string message,
            std::string assetId = {}, std::filesystem::path owner = {},
            std::string source = {}, std::filesystem::path resolved = {})
        {
            DependencyDiagnostic diagnostic;
            diagnostic.code = code;
            diagnostic.message = std::move(message);
            diagnostic.assetId = std::move(assetId);
            diagnostic.ownerPath = std::move(owner);
            diagnostic.sourceReference = std::move(source);
            diagnostic.resolvedPath = std::move(resolved);
            return diagnostic;
        }
    }

    DependencyAnalysisResult DependencyExtractionService::Analyze(
        const DependencyAnalysisRequest& request) const
    {
        DependencyAnalysisResult result;
        const auto started = Clock::now();
        const auto finish = [&]() {
            result.metrics.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started);
        };
        const auto fail = [&](DependencyDiagnostic diagnostic, DependencyAnalysisStatus status =
            DependencyAnalysisStatus::Failed) {
            result.status = status;
            result.diagnostics.push_back(std::move(diagnostic));
            result.graph.clear();
            result.edges.clear();
            result.reachableAssetIds.clear();
            finish();
            return result;
        };

        if (request.options.maxAssets == 0 || request.options.maxEdges == 0 ||
            request.options.maxDepth == 0 || request.options.maxReferencesPerAsset == 0 || request.options.maxTotalReferences == 0 ||
            request.options.maxDuration.count() <= 0)
            return fail(MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                "Dependency analysis limits must all be greater than zero."));

        std::stop_source combinedCancellation;
        std::stop_callback userCancellation(request.cancellation,
            [&combinedCancellation]() { combinedCancellation.request_stop(); });
        std::atomic_bool timedOut{ false };
        std::jthread timeoutThread([&](std::stop_token stop) {
            std::mutex mutex;
            std::condition_variable_any condition;
            std::unique_lock lock(mutex);
            const bool completed = condition.wait_for(lock, stop, request.options.maxDuration, [] { return false; });
            if (!completed && !stop.stop_requested())
            {
                timedOut.store(true, std::memory_order_relaxed);
                combinedCancellation.request_stop();
            }
        });
        if (combinedCancellation.stop_requested())
            return fail(MakeDiagnostic(DependencyDiagnosticCode::Cancelled,
                "Dependency analysis was cancelled before it started."), DependencyAnalysisStatus::Cancelled);

        std::error_code ec;
        const auto root = std::filesystem::canonical(request.projectRoot, ec);
        if (ec || !std::filesystem::is_directory(root, ec) || ec)
            return fail(MakeDiagnostic(DependencyDiagnosticCode::InvalidProjectRoot,
                "Project root does not exist or is not a readable directory."));

        if (request.assets.size() > request.options.maxAssets)
            return fail(MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                "Registered asset count exceeds the configured maximum."));

        struct IndexedAsset
        {
            const AssetRecord* record = nullptr;
            std::filesystem::path canonicalPath;
            std::filesystem::path relativePath;
        };
        std::unordered_map<std::string, std::size_t> byId;
        std::unordered_map<std::string, std::size_t> byPath;
        std::vector<IndexedAsset> index;
        index.reserve(request.assets.size());
        result.metrics.registeredAssets = request.assets.size();

        for (std::size_t i = 0; i < request.assets.size(); ++i)
        {
            if (timedOut.load(std::memory_order_relaxed))
                return fail(MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                    "Dependency analysis exceeded the configured time budget while validating the registry."));
            if (combinedCancellation.stop_requested())
                return fail(MakeDiagnostic(DependencyDiagnosticCode::Cancelled,
                    "Dependency analysis was cancelled while validating the registry."),
                    DependencyAnalysisStatus::Cancelled);
            const auto& asset = request.assets[i];
            if (asset.id.empty())
                return fail(MakeDiagnostic(DependencyDiagnosticCode::InvalidAssetId,
                    "Asset registry contains an empty asset ID.", asset.id, asset.relativePath));
            if (!byId.emplace(asset.id, i).second)
                return fail(MakeDiagnostic(DependencyDiagnosticCode::DuplicateAssetId,
                    "Asset registry contains a duplicate asset ID.", asset.id, asset.relativePath));

            const auto& relative = asset.relativePath;
            if (relative.empty() || relative.is_absolute() || relative.has_root_name() ||
                relative.has_root_directory())
                return fail(MakeDiagnostic(DependencyDiagnosticCode::InvalidAssetPath,
                    "Registered asset path must be project-relative.", asset.id, relative));
            for (const auto& component : relative)
                if (component == "." || component == "..")
                    return fail(MakeDiagnostic(DependencyDiagnosticCode::InvalidAssetPath,
                        "Registered asset path contains a dot or parent component.", asset.id, relative));

            const auto canonical = std::filesystem::canonical(root / relative, ec);
            if (ec || !IsWithin(root, canonical) || !std::filesystem::is_regular_file(canonical, ec) || ec)
                return fail(MakeDiagnostic(DependencyDiagnosticCode::InvalidAssetPath,
                    "Registered asset is missing, not a regular file, or resolves outside the project root.",
                    asset.id, relative));

            const auto canonicalRelative = canonical.lexically_relative(root);
            const auto key = PathKey(canonicalRelative);
            if (!byPath.emplace(key, i).second)
                return fail(MakeDiagnostic(DependencyDiagnosticCode::DuplicateAssetPath,
                    "Multiple registry records resolve to the same normalized project path.",
                    asset.id, relative));
            index.push_back({ &asset, canonical, canonicalRelative });
        }

        if (request.rootAssetIds.empty())
            return fail(MakeDiagnostic(DependencyDiagnosticCode::MissingRootAsset,
                "At least one explicit root asset ID is required."));
        if (request.rootAssetIds.size() > request.options.maxAssets)
            return fail(MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                "Root asset count exceeds the configured asset maximum."));

        std::vector<std::string> roots = request.rootAssetIds;
        std::sort(roots.begin(), roots.end());
        roots.erase(std::unique(roots.begin(), roots.end()), roots.end());
        for (const auto& id : roots)
            if (!byId.contains(id))
                return fail(MakeDiagnostic(DependencyDiagnosticCode::MissingRootAsset,
                    "Requested root asset ID is not present in the registry.", id));

        enum class Visit : std::uint8_t { Unvisited, Visiting, Visited };
        std::unordered_map<std::string, Visit> visits;
        DependencyGraph candidateGraph;
        std::vector<DependencyEdge> candidateEdges;
        std::vector<std::string> candidateReachable;
        DependencyExtractorRegistry extractors;

        struct Frame
        {
            std::string id;
            std::size_t assetIndex = 0;
            std::size_t nextReference = 0;
            std::size_t depth = 0;
            std::vector<AssetDependencyReference> references;
        };
        std::vector<Frame> stack;
        std::size_t uniqueEdgeCount = 0;
        stack.reserve((std::min)(request.options.maxDepth, roots.size() + 64));

        const auto pushAsset = [&](const std::string& id, std::size_t depth,
            std::vector<Frame>& frames) -> std::optional<DependencyDiagnostic>
        {
            if (depth > request.options.maxDepth)
                return MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                    "Dependency traversal depth exceeds the configured maximum.", id);
            if (visits[id] == Visit::Visiting)
                return MakeDiagnostic(DependencyDiagnosticCode::CycleDetected,
                    "Dependency cycle detected at asset ID: " + id, id);
            if (visits[id] == Visit::Visited)
                return std::nullopt;

            const auto found = byId.find(id);
            if (found == byId.end())
                return MakeDiagnostic(DependencyDiagnosticCode::MissingDependency,
                    "Dependency references an asset ID that is not registered.", id);
            const auto& entry = index[found->second];
            std::vector<AssetDependencyReference> references;
            std::string extractionError;
            if (!extractors.Extract(entry.record->type, root, entry.canonicalPath,
                references, extractionError, combinedCancellation.get_token()))
            {
                if (timedOut.load(std::memory_order_relaxed))
                    return MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                        "Dependency extraction exceeded the configured time budget.", id, entry.relativePath);
                if (combinedCancellation.stop_requested())
                    return MakeDiagnostic(DependencyDiagnosticCode::Cancelled,
                        "Dependency extraction was cancelled.", id, entry.relativePath);
                const auto unsupported = extractionError.find("No pinned-reader dependency extractor") != std::string::npos ||
                    extractionError.find("No dependency extractor registered") != std::string::npos;
                const auto unsafe = extractionError.find("Unsafe") != std::string::npos ||
                    extractionError.find("escapes the project root") != std::string::npos ||
                    extractionError.find("Encoded path separator") != std::string::npos ||
                    extractionError.find("Control characters") != std::string::npos ||
                    extractionError.find("External network dependency") != std::string::npos ||
                    extractionError.find("percent-encoding") != std::string::npos ||
                    extractionError.find("Drive-qualified") != std::string::npos;
                const auto code = unsupported ? DependencyDiagnosticCode::UnsupportedFormat :
                    (unsafe ? DependencyDiagnosticCode::UnsafeReference : DependencyDiagnosticCode::ExtractorFailure);
                return MakeDiagnostic(code, extractionError.empty() ? "Dependency extractor failed." : extractionError,
                    id, entry.relativePath);
            }
            if (references.size() > request.options.maxReferencesPerAsset)
                return MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                    "Asset reference count exceeds the configured maximum.", id, entry.relativePath);

            visits[id] = Visit::Visiting;
            candidateGraph.try_emplace(id);
            candidateReachable.push_back(id);
            ++result.metrics.visitedAssets;
            result.metrics.referencesExamined += references.size();
            if (result.metrics.referencesExamined > request.options.maxTotalReferences)
                return MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                    "Total dependency reference count exceeds the configured maximum.", id, entry.relativePath);
            frames.push_back({ id, found->second, 0, depth, std::move(references) });
            return std::nullopt;
        };

        for (const auto& rootId : roots)
        {
            if (visits[rootId] == Visit::Visited)
                continue;
            if (auto diagnostic = pushAsset(rootId, 0, stack))
                return fail(std::move(*diagnostic));

            while (!stack.empty())
            {
                if (timedOut.load(std::memory_order_relaxed))
                    return fail(MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                        "Dependency analysis exceeded the configured time budget.", stack.back().id,
                        index[stack.back().assetIndex].relativePath));
                if (combinedCancellation.stop_requested())
                    return fail(MakeDiagnostic(DependencyDiagnosticCode::Cancelled,
                        "Dependency analysis was cancelled.", stack.back().id,
                        index[stack.back().assetIndex].relativePath), DependencyAnalysisStatus::Cancelled);
                if (Clock::now() - started > request.options.maxDuration)
                    return fail(MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                        "Dependency analysis exceeded its time budget.", stack.back().id,
                        index[stack.back().assetIndex].relativePath));

                auto& frame = stack.back();
                if (frame.nextReference >= frame.references.size())
                {
                    visits[frame.id] = Visit::Visited;
                    stack.pop_back();
                    continue;
                }

                const auto reference = frame.references[frame.nextReference++];
                const auto targetKey = PathKey(reference.relativePath);
                const auto target = byPath.find(targetKey);
                if (target == byPath.end())
                    return fail(MakeDiagnostic(DependencyDiagnosticCode::MissingDependency,
                        "Missing nested dependency '" + reference.source + "'.",
                        frame.id, index[frame.assetIndex].relativePath,
                        reference.source, reference.relativePath));

                const auto& targetAsset = index[target->second];
                const auto& targetId = targetAsset.record->id;
                auto& outgoing = candidateGraph[frame.id];
                const bool inserted = outgoing.insert(targetId).second;
                if (inserted && ++uniqueEdgeCount > request.options.maxEdges)
                    return fail(MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                        "Dependency edge count exceeds the configured maximum.",
                        frame.id, index[frame.assetIndex].relativePath));
                candidateEdges.push_back({ frame.id, targetId,
                    index[frame.assetIndex].relativePath, reference.source });

                const auto state = visits[targetId];
                if (state == Visit::Visiting)
                    return fail(MakeDiagnostic(DependencyDiagnosticCode::CycleDetected,
                        "Dependency cycle detected from '" + frame.id + "' to '" + targetId + "'.",
                        frame.id, index[frame.assetIndex].relativePath,
                        reference.source, targetAsset.relativePath));
                if (state == Visit::Visited)
                    continue;
                if (auto diagnostic = pushAsset(targetId, frame.depth + 1, stack))
                    return fail(std::move(*diagnostic));
            }
        }

        std::sort(candidateReachable.begin(), candidateReachable.end());
        std::sort(candidateEdges.begin(), candidateEdges.end(),
            [](const DependencyEdge& left, const DependencyEdge& right) {
                if (left.fromAssetId != right.fromAssetId) return left.fromAssetId < right.fromAssetId;
                if (left.toAssetId != right.toAssetId) return left.toAssetId < right.toAssetId;
                if (left.sourcePath != right.sourcePath) return left.sourcePath < right.sourcePath;
                return left.sourceReference < right.sourceReference;
            });
        if (timedOut.load(std::memory_order_relaxed))
            return fail(MakeDiagnostic(DependencyDiagnosticCode::ResourceLimitExceeded,
                "Dependency analysis exceeded its time budget while ordering the result."));
        if (combinedCancellation.stop_requested())
            return fail(MakeDiagnostic(DependencyDiagnosticCode::Cancelled,
                "Dependency analysis was cancelled before result publication."),
                DependencyAnalysisStatus::Cancelled);
        result.metrics.uniqueEdges = 0;
        for (const auto& [from, targets] : candidateGraph)
            result.metrics.uniqueEdges += targets.size();
        result.graph = std::move(candidateGraph);
        result.edges = std::move(candidateEdges);
        result.reachableAssetIds = std::move(candidateReachable);
        result.status = DependencyAnalysisStatus::Succeeded;
        timeoutThread.request_stop();
        finish();
        return result;
    }

    bool DependencyExtractionService::Resolve(const std::filesystem::path& projectRoot,
        const std::vector<AssetRecord>& assets, DependencyGraph& graph,
        const CancellationCheck& cancelled, std::string& error) const
    {
        error.clear();
        std::vector<std::string> roots;
        for (const auto& [owner, dependencies] : graph)
            if (owner.starts_with("scene:") || owner.starts_with("timeline:"))
                roots.insert(roots.end(), dependencies.begin(), dependencies.end());

        if (cancelled && cancelled())
        {
            error = "Export cancelled";
            return false;
        }
        if (roots.empty())
            return true;
        DependencyAnalysisRequest request;
        request.projectRoot = projectRoot;
        request.assets = assets;
        request.rootAssetIds = std::move(roots);
        std::stop_source legacyCancellation;
        std::jthread cancellationPoller([&](std::stop_token stop) {
            while (!stop.stop_requested())
            {
                if (cancelled)
                {
                    try
                    {
                        if (cancelled()) { legacyCancellation.request_stop(); return; }
                    }
                    catch (...) { legacyCancellation.request_stop(); return; }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        });
        request.cancellation = legacyCancellation.get_token();
        auto result = Analyze(request);
        cancellationPoller.request_stop();
        cancellationPoller.join();
        if (!result.Succeeded())
        {
            error = result.diagnostics.empty() ? "Dependency analysis failed." : result.diagnostics.front().message;
            return false;
        }
        if (cancelled && cancelled())
        {
            error = "Export cancelled";
            return false;
        }

        auto committed = graph;
        for (const auto& [id, dependencies] : result.graph)
        {
            auto& target = committed[id];
            target.insert(dependencies.begin(), dependencies.end());
        }
        graph.swap(committed);
        return true;
    }
}
