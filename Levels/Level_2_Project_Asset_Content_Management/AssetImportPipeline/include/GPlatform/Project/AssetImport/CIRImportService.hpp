#pragma once
#include "GPlatform/Project/AssetImport/DependencyAwareArtifactStore.hpp"
#include "GPlatform/Project/AssetImport/AssetImportFileWatcher.hpp"
#include "GPlatform/Project/AssetImport/ImportSession.hpp"
#include "GPlatform/Project/AssetImport/ImporterRegistry.hpp"
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
namespace GPlatform::Project::AssetImport {
class CIRImportService final {
public:
 CIRImportService(ImporterRegistry& importers, DependencyAwareArtifactStore& artifacts,
                  Core::JobSystem& jobs);
 CIRImportService(const CIRImportService&)=delete;
 CIRImportService& operator=(const CIRImportService&)=delete;
 ~CIRImportService();
 [[nodiscard]] std::shared_ptr<ImportSession> ImportAsset(
     std::string assetId, std::filesystem::path sourceRelativePath,
     AssetType sourceType, Core::JobPriority priority=Core::JobPriority::Normal);
 // Returns IDs for which a real CIR import job was successfully queued.
 [[nodiscard]] std::vector<std::string> ScheduleReimportsForChangedDependency(
     const std::filesystem::path& changedRelativePath,
     Core::JobPriority priority=Core::JobPriority::High);
 [[nodiscard]] std::size_t ActiveSessionCount() const;
 // Starts/stops recursive project watching; cache files are excluded automatically.
 [[nodiscard]] bool StartWatching();
 [[nodiscard]] bool IsWatching() const;
 void StopWatching() noexcept;
private:
 [[nodiscard]] ImportResult<CIRDocument> ImportAndPublish(
     const std::string& assetId,const std::filesystem::path& sourceRelativePath,
     AssetType sourceType,std::stop_token token,
     const ImportSession::ProgressReporter& progress);
 ImporterRegistry& m_importers;
 DependencyAwareArtifactStore& m_artifacts;
 Core::JobSystem& m_jobs;
 mutable std::mutex m_mutex;
 std::unordered_map<std::string,std::shared_ptr<ImportSession>> m_sessions;
 std::unique_ptr<AssetImportFileWatcher> m_watcher;
};
}
