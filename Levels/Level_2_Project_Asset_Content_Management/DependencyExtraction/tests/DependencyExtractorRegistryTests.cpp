#include "GPlatform/Project/DependencyExtractorRegistry.hpp"
#include "GPlatform/Project/DependencyExtractionService.hpp"
#include <cassert>
#include <cstdint>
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
        asset << R"({"asset":{"version":"2.0"},"buffers":[{"uri":"buffer.bin","byteLength":1}]})";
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
        std::ofstream(root / "a.gltf") << R"({"asset":{"version":"2.0"},"buffers":[{"uri":"b.gltf","byteLength":1}]})";
        std::ofstream(root / "b.gltf") << R"({"asset":{"version":"2.0"},"buffers":[{"uri":"a.gltf","byteLength":1}]})";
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
        asset << R"({"asset":{"version":"2.0"},"buffers":[{"uri":"missing.bin","byteLength":1}]})";
    }
    model.relativePath = "missing.gltf";
    graph.clear();
    graph["scene:startup"].insert("model-guid");
    graph.try_emplace("model-guid");
    error.clear();
    assert(!service.Resolve(root, {model}, graph, [] { return false; }, error));
    assert(error.find("Missing nested dependency") != std::string::npos);
    assert(graph.size() == 2);
    assert(graph.at("model-guid").empty()); // Failed resolution did not publish partial edges.

    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / "textures");
    {
        std::ofstream asset(root / "model.gltf", std::ios::binary);
        asset << R"({"asset":{"version":"2.0"},"buffers":[{"uri":"buffer.bin","byteLength":1}],"images":[{"uri":"textures/albedo.png"}]})";
    }
    std::ofstream(root / "buffer.bin").put('\0');
    std::ofstream(root / "textures/albedo.png").put('\0');
    DependencyExtractorRegistry registry;
    std::vector<AssetDependencyReference> dependencies;
    error.clear();
    assert(registry.Extract(AssetType::Model, root, root / "model.gltf", dependencies, error));
    assert(error.empty());
    assert(dependencies.size() == 2);
    assert(dependencies[0].relativePath == std::filesystem::path("buffer.bin"));
    assert(dependencies[1].relativePath == std::filesystem::path("textures/albedo.png"));

    // OBJ/MTL quoted paths, map options, and comments are parsed as references.
    {
        std::ofstream obj(root / "quoted.obj");
        obj << "# mtllib ignored.mtl\\nmtllib \\"materials with space.mtl\\" # trailing comment\\n";
        std::ofstream mtl(root / "materials with space.mtl");
        mtl << "newmtl sample\\nmap_Kd -s 1 1 1 \\"textures/albedo.png\\" # texture comment\\n";
    }
    dependencies.clear();
    error.clear();
    assert(registry.Extract(AssetType::Model, root, root / "quoted.obj", dependencies, error));
    assert(dependencies.size() == 1);
    assert(dependencies.front().relativePath == std::filesystem::path("materials with space.mtl"));
    dependencies.clear();
    error.clear();
    assert(registry.Extract(AssetType::Material, root, root / "materials with space.mtl", dependencies, error));
    assert(dependencies.size() == 1);
    assert(dependencies.front().relativePath == std::filesystem::path("textures/albedo.png"));

    // Quoted shader includes with trailing line comments are recognized.
    std::filesystem::create_directories(root / "include");
    std::ofstream(root / "include/common.hlsl") << "float4 Common();\\n";
    std::ofstream(root / "surface.hlsl") << "#include \\"include/common.hlsl\\" // local include\\n";
    dependencies.clear();
    error.clear();
    assert(registry.Extract(AssetType::Shader, root, root / "surface.hlsl", dependencies, error));
    assert(dependencies.size() == 1);
    assert(dependencies.front().relativePath == std::filesystem::path("include/common.hlsl"));

    // A valid GLB JSON chunk is parsed through the same glTF 2.0 document parser.
    {
        std::string json = R"({"asset":{"version":"2.0"},"buffers":[{"uri":"buffer.bin","byteLength":1}]})";
        while ((json.size() % 4U) != 0U) json.push_back(' ');
        std::ofstream glb(root / "valid.glb", std::ios::binary);
        const auto writeU32 = [](std::ofstream& stream, std::uint32_t value) {
            for (unsigned shift = 0; shift < 32; shift += 8)
                stream.put(static_cast<char>((value >> shift) & 0xffU));
        };
        glb.write("glTF", 4);
        writeU32(glb, 2);
        writeU32(glb, static_cast<std::uint32_t>(12U + 8U + json.size()));
        writeU32(glb, static_cast<std::uint32_t>(json.size()));
        writeU32(glb, 0x4e4f534aU);
        glb.write(json.data(), static_cast<std::streamsize>(json.size()));
    }
    dependencies.clear();
    error.clear();
    assert(registry.Extract(AssetType::Model, root, root / "valid.glb", dependencies, error));
    assert(dependencies.size() == 1);
    assert(dependencies.front().relativePath == std::filesystem::path("buffer.bin"));

    {
        std::ofstream asset(root / "external.gltf", std::ios::binary);
        asset << R"({"asset":{"version":"2.0"},"buffers":[{"uri":"https://example.invalid/remote.bin","byteLength":1}]})";
    }
    dependencies.clear();
    error.clear();
    assert(!registry.Extract(AssetType::Model, root, root / "external.gltf", dependencies, error));
    assert(!error.empty());

    // Malformed JSON and malformed GLB chunk layouts fail closed.
    {
        std::ofstream asset(root / "malformed.gltf", std::ios::binary);
        asset << R"({"buffers":[{"uri":]})";
    }
    dependencies.clear();
    error.clear();
    assert(!registry.Extract(AssetType::Model, root, root / "malformed.gltf", dependencies, error));
    assert(!error.empty());

    {
        std::ofstream asset(root / "bad.glb", std::ios::binary);
        const char invalidHeader[] = { 'g','l','T','F', 2,0,0,0, 20,0,0,0, 4,0,0,0, 'B','A','D','!' };
        asset.write(invalidHeader, sizeof(invalidHeader));
    }
    dependencies.clear();
    error.clear();
    assert(!registry.Extract(AssetType::Model, root, root / "bad.glb", dependencies, error));
    assert(!error.empty());

    // Malformed URI escapes and encoded separators are rejected.
    {
        std::ofstream asset(root / "unsafe.gltf", std::ios::binary);
        asset << R"({"asset":{"version":"2.0"},"buffers":[{"uri":"%2e%2e%2foutside.bin","byteLength":1}]})";
    }
    dependencies.clear();
    error.clear();
    assert(!registry.Extract(AssetType::Model, root, root / "unsafe.gltf", dependencies, error));
    assert(!error.empty());

    AssetRecord unsafeAsset{ "unsafe-guid", "unsafe.gltf", AssetType::Model };
    request.assets = { unsafeAsset };
    request.rootAssetIds = { unsafeAsset.id };
    const auto unsafeResult = service.Analyze(request);
    assert(!unsafeResult.Succeeded());
    assert(unsafeResult.diagnostics.front().code == DependencyDiagnosticCode::UnsafeReference);

    std::stop_source cancellation;
    cancellation.request_stop();
    request.assets = { model, buffer };
    request.rootAssetIds = { model.id };
    request.cancellation = cancellation.get_token();
    const auto cancelled = service.Analyze(request);
    assert(cancelled.status == DependencyAnalysisStatus::Cancelled);
    assert(cancelled.graph.empty());

    assert(!registry.Register(AssetType::Model, {}));
    std::filesystem::remove_all(root, ec);
    return 0;
}
