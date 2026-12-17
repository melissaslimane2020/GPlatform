#include "GPlatform/Project/AssetImport/SecureAssetPathResolver.hpp"
#include <system_error>
namespace GPlatform::Project::AssetImport {
namespace {
void SetDiagnostic(ImportDiagnostic& d, ImportError code, const std::filesystem::path& path, const char* message) noexcept {
 d.severity=DiagnosticSeverity::Error; d.stage=ImportStage::PathResolution; d.code=code; d.sourcePath=path;
 try { d.message=message; } catch (...) {}
}
bool HasParentTraversal(const std::filesystem::path& path) noexcept {
 for (const auto& component:path) if (component=="..") return true;
 return false;
}
bool LooksLikeUri(const std::filesystem::path& path) {
 return path.generic_string().find("://")!=std::string::npos;
}
}
SecureAssetPathResolver::SecureAssetPathResolver(std::filesystem::path root) {
 std::error_code ec; m_canonicalRoot=std::filesystem::canonical(std::move(root),ec);
 if(ec || !std::filesystem::is_directory(m_canonicalRoot,ec) || ec) m_canonicalRoot.clear();
}
bool SecureAssetPathResolver::IsContained(const std::filesystem::path& path) const noexcept {
 if(m_canonicalRoot.empty() || path.empty()) return false;
 std::error_code ec; auto current=path;
 while(!current.empty()) {
  ec.clear(); if(std::filesystem::equivalent(current,m_canonicalRoot,ec) && !ec) return true;
  const auto parent=current.parent_path(); if(parent==current) break; current=parent;
 }
 return false;
}
bool SecureAssetPathResolver::ResolveProjectFile(const std::filesystem::path& relative,
 const ImportLimits& limits, ResolvedAssetFile& result, ImportDiagnostic& diagnostic) const noexcept {
 if(relative.empty()) { SetDiagnostic(diagnostic,ImportError::InvalidRequest,relative,"Asset path is empty."); return false; }
 if(relative.is_absolute() || relative.has_root_name() || relative.has_root_directory() || LooksLikeUri(relative)) {
  SetDiagnostic(diagnostic,ImportError::AbsolutePathRejected,relative,"Absolute, rooted, UNC, and URI asset paths are not permitted."); return false;
 }
 if(HasParentTraversal(relative)) {
  SetDiagnostic(diagnostic,ImportError::PathTraversalRejected,relative,"Project asset paths must not contain parent-directory traversal."); return false;
 }
 return ResolveCandidate(m_canonicalRoot/relative,relative,limits,result,diagnostic);
}
bool SecureAssetPathResolver::ResolveDependencyFile(const std::filesystem::path& parentSource,
 const std::filesystem::path& dependency, const ImportLimits& limits,
 ResolvedAssetFile& result, ImportDiagnostic& diagnostic) const noexcept {
 if(parentSource.empty() || dependency.empty()) {
  SetDiagnostic(diagnostic,ImportError::InvalidRequest,dependency,"Dependency path and parent source are required."); return false;
 }
 if(dependency.is_absolute() || dependency.has_root_name() || dependency.has_root_directory() || LooksLikeUri(dependency)) {
  SetDiagnostic(diagnostic,ImportError::AbsolutePathRejected,dependency,"Absolute, rooted, UNC, and URI dependency paths are not permitted."); return false;
 }
 std::error_code ec; const auto parent=std::filesystem::canonical(parentSource,ec);
 if(ec || !IsContained(parent)) {
  SetDiagnostic(diagnostic,ImportError::PathOutsideProject,parentSource,"Dependency parent is not a file inside the project sandbox."); return false;
 }
 return ResolveCandidate(parent.parent_path()/dependency,dependency,limits,result,diagnostic);
}
bool SecureAssetPathResolver::ResolveCandidate(const std::filesystem::path& candidate,
 const std::filesystem::path& diagnosticPath, const ImportLimits& limits,
 ResolvedAssetFile& result, ImportDiagnostic& diagnostic) const noexcept {
 std::error_code ec; const auto canonical=std::filesystem::canonical(candidate,ec);
 if(ec) { SetDiagnostic(diagnostic,ImportError::SourceNotFound,diagnosticPath,"Asset source does not exist or cannot be canonicalized."); return false; }
 if(!IsContained(canonical)) { SetDiagnostic(diagnostic,ImportError::PathOutsideProject,diagnosticPath,"Resolved asset path escapes the project sandbox."); return false; }
 if(!std::filesystem::is_regular_file(canonical,ec) || ec) {
  SetDiagnostic(diagnostic,ImportError::SourceNotRegularFile,diagnosticPath,"Asset source is not a regular file."); return false;
 }
 const auto size=std::filesystem::file_size(canonical,ec);
 if(ec) { SetDiagnostic(diagnostic,ImportError::SourceNotFound,diagnosticPath,"Unable to determine the asset source size."); return false; }
 if(size>limits.maxSourceFileBytes) { SetDiagnostic(diagnostic,ImportError::SourceTooLarge,diagnosticPath,"Asset source exceeds the configured per-file byte limit."); return false; }
 result.absolutePath=canonical; result.sizeBytes=size; return true;
}
}