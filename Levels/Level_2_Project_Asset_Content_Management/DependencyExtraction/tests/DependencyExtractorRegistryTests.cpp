#include "GPlatform/Project/DependencyExtractorRegistry.hpp"
#include "GPlatform/Project/DependencyExtractionService.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>
int main()
{
    using namespace GPlatform::Project;
    const auto root = std::filesystem::temp_directory_path() / "GPlatformDependencyExtractionTests";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root);
    std::string error;

    {
        std::ofstream asset(root / "graph.gltf", std::ios::binary);
        asset << R"({"buffers":[{"uri":"buffer.bin"}]})";
        std::ofstream(root / "buffer.bin", std::ios::binary).put('x');
    }
    AssetRecord model;
    model.id = "model-guid";
    model.relativePath = "graph.gltf";
    model.type = AssetType::Model;
    AssetRecord buffer;
    buffer.id = "buffer-guid";
    buffer.relativePath = "buffer.bin";
    buffer.type = AssetType::Texture;
    DependencyExtractionService service;
    DependencyExtractionService::DependencyGraph graph;
    graph["scene:startup"].insert("model-guid");
    graph.try_emplace("model-guid");
    assert(service.Resolve(root, {model, buffer}, graph, [] { return false; }, error));
    assert(graph["model-guid"].contains("buffer-guid"));

    // Explicit-root API returns a deterministic, provenance-bearing result.
    DependencyAnalysisRequest request;
    request.projectRoot = root;
    request.assets = { model, buffer };
    request.rootAssetIds = { "model-guid" };
    const auto analysis = service.Analyze(request);
    assert(analysis.Succeeded());
    assert(analysis.schemaVersion == DependencyAnalysisResult::CurrentSchemaVersion);
    assert(analysis.reachableAssetIds.size() == 2);
    assert(analysis.edges.size() == 1);
    assert(analysis.edges.front().sourceReference == "buffer.bin");

    // Duplicate normalized registry paths are rejected before traversal.
    auto duplicate = buffer;
    duplicate.id = "duplicate-buffer-guid";
    request.assets.push_back(duplicate);
    const auto duplicateResult = service.Analyze(request);
    assert(!duplicateResult.Succeeded());
    assert(duplicateResult.diagnostics.front().code == DependencyDiagnosticCode::DuplicateAssetPath);
    assert(duplicateResult.graph.empty());

    // Unknown is not silently treated as a dependency-free format.
    std::ofstream(root / "unknown.bin", std::ios::binary).put('x');
    AssetRecord unknown;
    unknown.id = "unknown-guid";
    unknown.relativePath = "unknown.bin";
    unknown.type = AssetType::Unknown;
    request.assets = { unknown };
    request.rootAssetIds = { unknown.id };
    const auto unsupported = service.Analyze(request);
    assert(!unsupported.Succeeded());
    assert(unsupported.diagnostics.front().code == DependencyDiagnosticCode::UnsupportedFormat);

    // Cycles are reported with an explicit status code, not confused with shared nodes.
    {
        std::ofstream(root / "a.gltf") << R"({"buffers":[{"uri":"b.gltf"}]})";
        std::ofstream(root / "b.gltf") << R"({"buffers":[{"uri":"a.gltf"}]})";
    }
    AssetRecord a{ "a-guid", "a.gltf", AssetType::Model };
    AssetRecord b{ "b-guid", "b.gltf", AssetType::Model };
    request.assets = { a, b };
    request.rootAssetIds = { a.id };
    const auto cycle = service.Analyze(request);
    assert(!cycle.Succeeded());
    assert(cycle.diagnostics.front().code == DependencyDiagnosticCode::CycleDetected);
    assert(cycle.graph.empty());

    {
        std::ofstream asset(root / "missing.gltf", std::ios::binary);
        asset << R"({"buffers":[{"uri":"missing.bin"}]})";
    }
    model.relativePath = "missing.gltf";
    graph.clear();
    graph["scene:startup"].insert("model-guid");
    graph.try_emplace("model-guid");
    error.clear();
    assert(!service.Resolve(root, {model}, graph, [] { return false; }, error));
    assert(error.find("Missing nested dependency") != std::string::npos);

    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / "textures");
    {
        std::ofstream asset(root / "model.gltf", std::ios::binary);
        asset << R"({"buffers":[{"uri":"buffer.bin"}],"images":[{"uri":"textures/albedo.png"}]})";
    }
    std::ofstream(root / "buffer.bin").put('\0');
    std::ofstream(root / "textures/albedo.png").put('\0');
    DependencyExtractorRegistry registry;
    std::vector<AssetDependencyReference> dependencies;
    assert(registry.Extract(AssetType::Model, root, root / "model.gltf", dependencies, error));
    assert(error.empty());
    assert(dependencies.size() == 2);
    assert(dependencies[0].relativePath == std::filesystem::path("buffer.bin"));
    assert(dependencies[1].relativePath == std::filesystem::path("textures/albedo.png"));
    {
        std::ofstream asset(root / "external.gltf", std::ios::binary);
        asset << R"({"buffers":[{"uri":"https://example.invalid/remote.bin"}]})";
    }
    dependencies.clear();
    error.clear();
    assert(!registry.Extract(AssetType::Model, root, root / "external.gltf", dependencies, error));
    assert(!error.empty());
    assert(!registry.Register(AssetType::Model, {}));
    std::filesystem::remove_all(root, ec);
    return 0;
}
