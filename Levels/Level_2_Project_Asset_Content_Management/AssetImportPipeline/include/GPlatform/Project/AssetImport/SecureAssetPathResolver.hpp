#pragma once
#include "GPlatform/Project/AssetImport/ImportContracts.hpp"
namespace GPlatform::Project::AssetImport {
struct ResolvedAssetFile { std::filesystem::path absolutePath; std::uintmax_t sizeBytes = 0; };
class SecureAssetPathResolver final {
public:
 explicit SecureAssetPathResolver(std::filesystem::path projectRoot);
 [[nodiscard]] bool IsReady() const noexcept { return !m_canonicalRoot.empty(); }
 [[nodiscard]] const std::filesystem::path& ProjectRoot() const noexcept { return m_canonicalRoot; }
 [[nodiscard]] bool ResolveProjectFile(const std::filesystem::path& relativePath, const ImportLimits& limits,
  ResolvedAssetFile& result, ImportDiagnostic& diagnostic) const;
 [[nodiscard]] bool ResolveDependencyFile(const std::filesystem::path& parentSource,
  const std::filesystem::path& dependencyPath, const ImportLimits& limits,
  ResolvedAssetFile& result, ImportDiagnostic& diagnostic) const;
private:
 [[nodiscard]] bool ResolveCandidate(const std::filesystem::path& candidate,
  const std::filesystem::path& diagnosticPath, const ImportLimits& limits,
  ResolvedAssetFile& result, ImportDiagnostic& diagnostic) const;
 [[nodiscard]] bool IsContained(const std::filesystem::path& canonicalPath) const;
 std::filesystem::path m_canonicalRoot;
};
}