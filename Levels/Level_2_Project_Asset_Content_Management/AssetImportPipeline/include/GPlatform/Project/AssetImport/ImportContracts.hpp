#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>
namespace GPlatform::Project::AssetImport {
struct ImportLimits {
 std::uintmax_t maxSourceFileBytes = 512ULL * 1024ULL * 1024ULL;
 std::uintmax_t maxDecodedImageBytes = 256ULL * 1024ULL * 1024ULL;
 std::uint32_t maxImageDimension = 16384;
 std::uint64_t maxVertices = 10'000'000;
 std::uint64_t maxIndices = 30'000'000;
 std::uint32_t maxMaterials = 4096;
 std::uint32_t maxDependencies = 16384;
 std::uint64_t maxTotalWorkingBytes = 1024ULL * 1024ULL * 1024ULL;
 std::uint64_t maxImportDurationMilliseconds = 120000;
 std::uint32_t maxSceneNodes = 1000000;
 std::uint32_t maxAnimations = 4096;
 std::uint32_t maxBonesPerMesh = 65536;
 std::uint32_t maxMorphTargetsPerMesh = 4096;
 std::uint64_t maxAnimationKeys = 5000000;
};
enum class DiagnosticSeverity : std::uint8_t { Info, Warning, Error };
enum class ImportStage : std::uint8_t { PathResolution, Preflight, Probe, Parse, Decode, Normalize, Validate, Publish };
enum class ImportError : std::uint16_t {
 None, InvalidRequest, AbsolutePathRejected, PathTraversalRejected, PathOutsideProject,
 SourceNotFound, SourceNotRegularFile, SourceTooLarge, InvalidSourceData,
 ResourceLimitExceeded, UnsupportedFormat, DecoderUnavailable, DependencyRejected, ImportFailed
};
struct ImportDiagnostic {
 DiagnosticSeverity severity = DiagnosticSeverity::Error;
 ImportStage stage = ImportStage::Preflight;
 ImportError code = ImportError::ImportFailed;
 std::filesystem::path sourcePath;
 std::string message;
 std::uint64_t byteOffset = 0;
 std::uint32_t line = 0;
};
template <typename T> struct ImportResult {
 std::optional<T> value;
 std::vector<ImportDiagnostic> diagnostics;
 [[nodiscard]] bool Succeeded() const noexcept { return value.has_value(); }
 [[nodiscard]] explicit operator bool() const noexcept { return Succeeded(); }
 void AddDiagnostic(ImportDiagnostic diagnostic) { diagnostics.push_back(std::move(diagnostic)); }
};
}