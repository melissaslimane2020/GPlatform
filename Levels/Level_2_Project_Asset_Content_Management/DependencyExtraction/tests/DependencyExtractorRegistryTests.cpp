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

    {
        std::ofstream asset(root / "graph.gltf", std::ios::binary);
        asset << R"({"buffers":[{"uri":"buffer.bin"}]})";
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
    std::string error;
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
