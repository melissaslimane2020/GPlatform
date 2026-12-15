#include "GPlatform/Core/Configuration.hpp"
#include "GPlatform/Core/EventBus.hpp"
#include "GPlatform/Core/Memory.hpp"
#include "GPlatform/Core/ResourceManager.hpp"
#include "GPlatform/Core/SystemScheduler.hpp"
#include "GPlatform/Project/AssetRegistry.hpp"
#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/ProjectManifest.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Scene/World.hpp"
#include "GPlatform/Scene/WorldSerializer.hpp"
#include <sstream>
#include <cmath>
#include <stdexcept>
#include "GPlatform/Scene/StructuralChangeCommandBuffer.hpp"
#include "GPlatform/Scene/SceneManager.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Modeling/Geometry/Mesh.hpp"
#include "GPlatform/Modeling/Geometry/MeshOperations.hpp"
#include "GPlatform/Modeling/Geometry/MeshSerializer.hpp"

#include <cstdlib>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <limits>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <vector>
#include <memory>
#include <string>
#include <Windows.h>
#include <objbase.h>

namespace { void Require(bool value) { if (!value) std::abort(); } }

int main()
{
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Require(SUCCEEDED(comResult));

    using namespace GPlatform::Modeling;
    auto cube = PrimitiveFactory::Cube(2.0f);
    Require(cube.vertices.size() == 8 && cube.faces.size() == 6 && cube.edges.size() == 12);
    Require(cube.indices.size() == 36 && cube.Validate());
    auto plane = PrimitiveFactory::Plane();
    Require(plane.vertices.size() == 4 && plane.faces.size() == 1 && plane.Validate());
    auto circle = PrimitiveFactory::Circle(20);
    Require(circle.vertices.size() == 20 && circle.faces.empty() && circle.Validate());
    auto sphere = PrimitiveFactory::UVSphere(16, 8);
    auto cylinder = PrimitiveFactory::Cylinder(16);
    auto cone = PrimitiveFactory::Cone(16);
    auto torus = PrimitiveFactory::Torus(16, 8);
    auto capsule = PrimitiveFactory::Capsule(16, 4);
    Require(sphere.Validate() && cylinder.Validate() && cone.Validate() && torus.Validate() && capsule.Validate());
    Require(!sphere.vertices.empty() && !cylinder.indices.empty() && !cone.indices.empty());
    cube.SelectVertex(0);
    const auto originalPosition = cube.vertices[0].position;
    Mesh before = cube;
    cube.TransformSelected({1,0,0},{0,0,0},{1,1,1},SelectionMode::Vertex);
    Require(cube.vertices[0].position.x == originalPosition.x + 1.0f);
    UndoRedoStack history(4);
    history.Commit(before, cube);
    Require(history.CanUndo() && history.Undo(cube));
    Require(cube.vertices[0].position.x == originalPosition.x);
    Require(history.CanRedo() && history.Redo(cube));
    Require(cube.vertices[0].position.x == originalPosition.x + 1.0f);
    cube.SelectAll(SelectionMode::Face);
    Require(cube.selectedFaces.size() == cube.faces.size());
    cube.SelectEdge(0);
    Require(cube.selectedEdges.size() == 1);
    auto extruded = PrimitiveFactory::Cube();
    extruded.SelectFace(1);
    Require(MeshOperations::ExtrudeFaces(extruded, 0.5f));
    Require(extruded.Validate() && extruded.faces.size() == 10);
    auto inset = PrimitiveFactory::Cube();
    inset.SelectFace(1);
    Require(MeshOperations::InsetFaces(inset, 0.2f));
    Require(inset.Validate() && inset.faces.size() == 10);
    auto loopCut = PrimitiveFactory::Cube();
    loopCut.SelectFace(1);
    Require(MeshOperations::LoopCut(loopCut));
    Require(loopCut.Validate() && loopCut.faces.size() == 7);
    const auto nativeMeshPath = std::filesystem::temp_directory_path() / "gplatform-native-mesh.gpmesh";
    std::string meshError;
    Require(MeshSerializer::Save(extruded, nativeMeshPath, &meshError));
    Mesh reopenedMesh;
    Require(MeshSerializer::Load(reopenedMesh, nativeMeshPath, &meshError));
    Require(reopenedMesh.name == extruded.name && reopenedMesh.vertices.size() == extruded.vertices.size());
    Require(reopenedMesh.faces.size() == extruded.faces.size() && reopenedMesh.Validate());
    std::error_code meshFileError;
    std::filesystem::remove(nativeMeshPath, meshFileError);
    Mesh invalid;
    invalid.vertices.push_back({});
    invalid.faces.push_back({{0,1,2},{}});
    Require(!invalid.Validate());
    struct Ping { int value; };
    GPlatform::Core::EventBus events;
    int received = 0;
    const auto token = events.Subscribe<Ping>([&](const Ping& event) { received += event.value; });
    events.Publish(Ping{7});
    Require(received == 7);
    Require(events.Unsubscribe<Ping>(token));
    events.Publish(Ping{9});
    Require(received == 7);

    std::uint64_t selfToken = 0;
    selfToken = events.Subscribe<Ping>([&](const Ping&) { Require(events.Unsubscribe<Ping>(selfToken)); });
    events.Publish(Ping{1});
    events.Publish(Ping{1});

    // Component lifecycle events distinguish first insertion, replacement/update,
    // explicit removal, entity teardown, and component-set replacement.
    {
        struct LifecycleProbe { int value = 0; };
        using namespace GPlatform::Scene;
        GPlatform::Core::EventBus lifecycleBus;
        World lifecycleWorld;
        lifecycleWorld.SetEventBus(&lifecycleBus);
        std::vector<ComponentLifecycleEvent> lifecycleEvents;
        lifecycleBus.Subscribe<ComponentLifecycleEvent>([&](const ComponentLifecycleEvent& event)
        {
            if (event.component == std::type_index(typeid(LifecycleProbe)))
                lifecycleEvents.push_back(event);
        });

        const auto first = lifecycleWorld.CreateEntity("Lifecycle first");
        const auto firstHandle = lifecycleWorld.GetHandle(first);
        lifecycleWorld.AddComponent<LifecycleProbe>(first, LifecycleProbe{1});
        Require(lifecycleWorld.GetComponent<LifecycleProbe>(first)->value == 1);
        lifecycleWorld.AddComponent<LifecycleProbe>(first, LifecycleProbe{2});
        Require(lifecycleWorld.GetComponent<LifecycleProbe>(first)->value == 2);
        Require(lifecycleWorld.HasComponent<LifecycleProbe>(firstHandle));
        Require(lifecycleWorld.UpdateComponent<LifecycleProbe>(firstHandle,
            [](LifecycleProbe& component) { component.value = 3; }));
        Require(lifecycleWorld.GetComponent<LifecycleProbe>(first)->value == 3);
        Require(lifecycleWorld.RemoveComponent<LifecycleProbe>(first));
        Require(!lifecycleWorld.HasComponent<LifecycleProbe>(first));
        Require(!lifecycleWorld.RemoveComponent<LifecycleProbe>(first));
        Require(lifecycleEvents.size() == 4);
        Require(lifecycleEvents[0].action == ComponentLifecycleAction::Created);
        Require(lifecycleEvents[1].action == ComponentLifecycleAction::Updated);
        Require(lifecycleEvents[2].action == ComponentLifecycleAction::Updated);
        Require(lifecycleEvents[3].action == ComponentLifecycleAction::Destroyed);
        for (const auto& event : lifecycleEvents)
            Require(event.entity == first && event.handle == firstHandle);

        lifecycleEvents.clear();
        const auto second = lifecycleWorld.CreateEntity("Lifecycle teardown");
        const auto secondHandle = lifecycleWorld.GetHandle(second);
        lifecycleWorld.AddComponent<LifecycleProbe>(second, LifecycleProbe{3});
        Require(lifecycleWorld.DestroyEntity(secondHandle));
        Require(lifecycleEvents.size() == 2);
        Require(lifecycleEvents[0].action == ComponentLifecycleAction::Created);
        Require(lifecycleEvents[1].action == ComponentLifecycleAction::Destroyed);
        Require(lifecycleEvents[1].handle == secondHandle);
        Require(lifecycleWorld.ComponentCount<LifecycleProbe>() == 0);

        // Replacing a destination's component set emits destruction for the old
        // instance and creation for the copied-in instance.
        lifecycleEvents.clear();
        World sourceWorld;
        World destinationWorld;
        sourceWorld.AddComponent<LifecycleProbe>(sourceWorld.CreateEntity("Source"), LifecycleProbe{30});
        const auto destinationEntity = destinationWorld.CreateEntity("Destination");
        destinationWorld.AddComponent<LifecycleProbe>(destinationEntity, LifecycleProbe{40});
        destinationWorld.SetEventBus(&lifecycleBus);
        lifecycleEvents.clear();
        Require(destinationWorld.ReplaceEntityComponentsFrom(destinationEntity, sourceWorld,
            sourceWorld.GetEntities().front().id));
        Require(lifecycleEvents.size() == 2);
        Require(lifecycleEvents[0].action == ComponentLifecycleAction::Destroyed);
        Require(lifecycleEvents[1].action == ComponentLifecycleAction::Created);
        Require(destinationWorld.GetComponent<LifecycleProbe>(destinationEntity)->value == 30);
    }

    // ECS system scheduling: stable dependency order, disabled/failed dependency
    // propagation, cycle/missing dependency validation, and runtime registration rules.
    {
        using GPlatform::Core::SystemScheduler;
        SystemScheduler scheduler;
        std::vector<std::string> calls;
        Require(scheduler.Register("render", {"physics", "animation"},
            [&](double dt) { Require(dt == 0.016); calls.push_back("render"); return true; }));
        Require(scheduler.Register("physics",
            [&](double dt) { Require(dt == 0.016); calls.push_back("physics"); return true; }));
        Require(scheduler.Register("animation", {"physics"},
            [&](double) { calls.push_back("animation"); return true; }));
        Require(scheduler.Register("audio", [&](double) { calls.push_back("audio"); return true; }));
        Require(scheduler.BuildSchedule());
        const auto order = scheduler.Schedule();
        Require(order.size() == 4);
        const auto physicsAt = std::find(order.begin(), order.end(), "physics");
        const auto animationAt = std::find(order.begin(), order.end(), "animation");
        const auto renderAt = std::find(order.begin(), order.end(), "render");
        Require(physicsAt < animationAt && animationAt < renderAt);
        Require(scheduler.Tick(0.016));
        Require((calls == std::vector<std::string>{"physics", "animation", "render", "audio"}));
        Require(scheduler.LastReport().executed.size() == 4);
        Require(scheduler.LastReport().failed.empty());

        calls.clear();
        Require(scheduler.SetEnabled("physics", false));
        Require(scheduler.Tick(0.016));
        Require(calls == std::vector<std::string>{"audio"});
        Require(scheduler.LastReport().skipped.size() == 3);
        Require(scheduler.SetEnabled("physics", true));

        // A failed prerequisite blocks its dependents but does not stop independent work.
        SystemScheduler failureScheduler;
        int independentRuns = 0;
        Require(failureScheduler.Register("base", [](double) { return false; }));
        Require(failureScheduler.Register("dependent", {"base"}, [](double) { return true; }));
        Require(failureScheduler.Register("independent", [&](double) { ++independentRuns; return true; }));
        Require(!failureScheduler.Tick(0.01));
        Require(failureScheduler.LastReport().failed.size() == 1);
        Require(failureScheduler.LastReport().skipped.size() == 1);
        Require(independentRuns == 1);

        SystemScheduler invalidScheduler;
        Require(invalidScheduler.Register("orphan", {"missing"}, [](double) { return true; }));
        Require(!invalidScheduler.Tick(0.01));
        Require(invalidScheduler.Error().find("Unknown dependency") != std::string::npos);

        SystemScheduler cycleScheduler;
        Require(cycleScheduler.Register("a", {"b"}, [](double) { return true; }));
        Require(cycleScheduler.Register("b", {"a"}, [](double) { return true; }));
        Require(!cycleScheduler.Tick(0.01));
        Require(cycleScheduler.Error().find("cycle") != std::string::npos);

        SystemScheduler mutationScheduler;
        Require(mutationScheduler.Register("root", [](double) { return true; }));
        Require(mutationScheduler.Register("child", {"root"}, [](double) { return true; }));
        Require(!mutationScheduler.Remove("root"));
        Require(mutationScheduler.SetEnabled("child", false));
        Require(!mutationScheduler.Tick(-0.1));
        Require(!mutationScheduler.Tick(std::numeric_limits<double>::infinity()));
        Require(mutationScheduler.Remove("child"));
        Require(mutationScheduler.Remove("root"));
        Require(mutationScheduler.Size() == 0);
    }

    // Parallel ECS execution: declared disjoint access runs concurrently;
    // conflicting write declarations serialize, and dependents wait for completion.
    {
        using GPlatform::Core::SystemScheduler;
        SystemScheduler parallel;
        std::atomic<int> active{0};
        std::atomic<int> maximumActive{0};
        std::atomic<int> completed{0};
        auto work = [&](double)
        {
            const int now = active.fetch_add(1) + 1;
            int observed = maximumActive.load();
            while (observed < now && !maximumActive.compare_exchange_weak(observed, now)) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            ++completed;
            --active;
            return true;
        };
        Require(parallel.RegisterParallel("position", {}, {}, {"position"}, work));
        Require(parallel.RegisterParallel("velocity", {}, {}, {"velocity"}, work));
        Require(parallel.Register("integrate", {"position", "velocity"},
            [&](double) { Require(active.load() == 0); return true; }));
        Require(parallel.Tick(0.016));
        Require(completed.load() == 2);
        Require(maximumActive.load() == 2);
        Require(parallel.LastReport().parallelExecuted.size() == 2);
        Require(parallel.LastReport().executed.size() == 3);

        SystemScheduler conflicting;
        active = 0;
        maximumActive = 0;
        completed = 0;
        Require(conflicting.RegisterParallel("writer-a", {}, {}, {"shared"}, work));
        Require(conflicting.RegisterParallel("writer-b", {}, {}, {"shared"}, work));
        Require(conflicting.Tick(0.016));
        Require(completed.load() == 2);
        Require(maximumActive.load() == 1);
        Require(conflicting.LastReport().parallelExecuted.empty());

        // Unannotated systems remain serial with parallel-safe systems.
        SystemScheduler conservative;
        active = 0;
        maximumActive = 0;
        completed = 0;
        Require(conservative.Register("legacy", work));
        Require(conservative.RegisterParallel("declared", {}, {}, {"other"}, work));
        Require(conservative.Tick(0.016));
        Require(maximumActive.load() == 1);
    }

    GPlatform::Core::LinearArena arena(256);
    auto* value = arena.Create<int>(42);
    Require(*value == 42 && arena.Used() >= sizeof(int));
    arena.Reset();
    Require(arena.Used() == 0);

    GPlatform::Core::PoolAllocator pool(sizeof(int), 2);
    void* first = pool.Allocate();
    void* second = pool.Allocate();
    Require(pool.InUse() == 2);
    pool.Deallocate(first);
    pool.Deallocate(first); // A duplicate free must not corrupt the free list.
    Require(pool.InUse() == 1);
    void* replacement = pool.Allocate();
    Require(replacement != second);
    pool.Deallocate(replacement);
    pool.Deallocate(second);
    Require(pool.InUse() == 0);

    int resourceLoadedEvents = 0;
    int resourceUnloadedEvents = 0;
    events.Subscribe<GPlatform::Core::ResourceLoadedEvent>([&](const auto&) { ++resourceLoadedEvents; });
    events.Subscribe<GPlatform::Core::ResourceUnloadedEvent>([&](const auto&) { ++resourceUnloadedEvents; });
    int resourceReloadedEvents = 0;
    events.Subscribe<GPlatform::Core::ResourceReloadedEvent>([&](const auto&) { ++resourceReloadedEvents; });
    GPlatform::Core::ResourceManager resources(&events);
    int loadCount = 0;
    auto resource = resources.Load<std::string>("Assets/example.txt",
        [&](const std::filesystem::path&) { ++loadCount; return std::make_shared<std::string>("loaded"); });
    auto cached = resources.Load<std::string>("Assets/example.txt",
        [&](const std::filesystem::path&) { ++loadCount; return std::make_shared<std::string>("duplicate"); });
    Require(cached == resource && loadCount == 1);
    Require(resource && *resource == "loaded");
    Require(resources.Find<std::string>("Assets/./example.txt") == resource);
    Require(resources.Count() == 1);
    auto byteResource = resources.Load<std::vector<std::byte>>("Assets/example.txt",
        [&](const std::filesystem::path&) { return std::make_shared<std::vector<std::byte>>(3); });
    Require(byteResource && resources.Find<std::vector<std::byte>>("Assets/example.txt") == byteResource);
    Require(resources.Count() == 2);
    Require(resources.Unload("Assets/example.txt"));
    Require(resources.Count() == 0);
    Require(resourceLoadedEvents == 2 && resourceUnloadedEvents == 1);

    // Reload replaces the cache entry atomically while existing handles keep the
    // previous object alive; failed reloads preserve the current cached object.
    auto reloaded = resources.Reload<std::string>("Assets/example.txt",
        [&](const std::filesystem::path&) { return std::make_shared<std::string>("reloaded"); });
    Require(reloaded && *reloaded == "reloaded");
    Require(resources.Find<std::string>("Assets/example.txt") == reloaded);
    Require(*resource == "loaded");
    Require(resourceReloadedEvents == 0); // The original path was explicitly unloaded.
    auto replacedAgain = resources.Reload<std::string>("Assets/example.txt",
        [&](const std::filesystem::path&) { return std::make_shared<std::string>("reloaded-again"); });
    Require(replacedAgain && *replacedAgain == "reloaded-again");
    Require(resources.Find<std::string>("Assets/example.txt") == replacedAgain);
    Require(*reloaded == "reloaded");
    Require(resourceReloadedEvents == 1);
    auto failedReload = resources.Reload<std::string>("Assets/example.txt",
        [&](const std::filesystem::path&) { return std::shared_ptr<std::string>{}; });
    Require(!failedReload && resources.Find<std::string>("Assets/example.txt") == replacedAgain);
    Require(resourceReloadedEvents == 1);
    resources.BeginShutdown();
    Require(!resources.Load<std::string>("Assets/rejected.txt",
        [&](const std::filesystem::path&) { return std::make_shared<std::string>("must-not-load"); }));
    resources.Clear();
    Require(resources.Count() == 0 && resourceUnloadedEvents == 2);
    resources.BeginStartup();
    Require(resources.IsAcceptingLoads());
    auto afterRestart = resources.Load<std::string>("Assets/restarted.txt",
        [&](const std::filesystem::path&) { return std::make_shared<std::string>("restarted"); });
    Require(afterRestart && *afterRestart == "restarted");

    const auto projectRoot = std::filesystem::temp_directory_path() / "gplatform-asset-registry-test";
    std::error_code ignored;
    std::filesystem::remove_all(projectRoot, ignored);
    std::filesystem::create_directories(projectRoot / "Assets");
    { std::ofstream file(projectRoot / "Assets" / "sample.bin", std::ios::binary); file << "GPlatform"; }
    Require(MeshSerializer::Save(plane, projectRoot / "Assets" / "native.gpmesh", &meshError));
    { std::ofstream file(projectRoot / "Assets" / "quad.obj"); file << "mtllib quad.mtl\nusemtl TestMaterial\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\nf 1/1 2/2 3/3 4/4\n"; }
    { std::ofstream file(projectRoot / "Assets" / "quad.mtl"); file << "newmtl TestMaterial\nKd 0.2 0.4 0.8\nd 0.75\nmap_Kd pixel.bmp\n"; }
    {
        BITMAPFILEHEADER fileHeader{};
        BITMAPINFOHEADER infoHeader{};
        fileHeader.bfType = 0x4D42;
        fileHeader.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
        fileHeader.bfSize = fileHeader.bfOffBits + 4;
        infoHeader.biSize = sizeof(BITMAPINFOHEADER);
        infoHeader.biWidth = 1; infoHeader.biHeight = 1;
        infoHeader.biPlanes = 1; infoHeader.biBitCount = 24;
        infoHeader.biCompression = BI_RGB; infoHeader.biSizeImage = 4;
        const unsigned char pixel[4]{0, 0, 255, 0};
        std::ofstream file(projectRoot / "Assets" / "pixel.bmp", std::ios::binary);
        file.write(reinterpret_cast<const char*>(&fileHeader), sizeof(fileHeader));
        file.write(reinterpret_cast<const char*>(&infoHeader), sizeof(infoHeader));
        file.write(reinterpret_cast<const char*>(pixel), sizeof(pixel));
    }
    GPlatform::Project::AssetRegistry registry;
    Require(registry.Scan(projectRoot, "Assets"));
    Require(registry.GetAssets().size() == 5);
    const auto* modelRecord = registry.FindByPath(std::filesystem::path("Assets") / "quad.obj");
    const auto* materialRecord = registry.FindByPath(std::filesystem::path("Assets") / "quad.mtl");
    Require(modelRecord && modelRecord->type == GPlatform::Project::AssetType::Model && modelRecord->sizeBytes > 0);
    Require(materialRecord && materialRecord->type == GPlatform::Project::AssetType::Material);
    const auto* textureRecord = registry.FindByPath(std::filesystem::path("Assets") / "pixel.bmp");
    Require(textureRecord && textureRecord->type == GPlatform::Project::AssetType::Texture);
    const auto* nativeMeshRecord = registry.FindByPath(std::filesystem::path("Assets") / "native.gpmesh");
    Require(nativeMeshRecord && nativeMeshRecord->type == GPlatform::Project::AssetType::NativeMesh);
    const auto* binaryRecord = registry.FindByPath(std::filesystem::path("Assets") / "sample.bin");
    Require(binaryRecord && binaryRecord->type == GPlatform::Project::AssetType::Unknown);
    auto assetBytes = registry.LoadBytesById(binaryRecord->id, projectRoot, resources);
    Require(assetBytes && assetBytes->size() == 9);
    Require(registry.LoadBytesById(binaryRecord->id, projectRoot, resources) == assetBytes);
    Require(resourceLoadedEvents == 4);
    GPlatform::Project::AssetPipeline pipeline(registry, resources, projectRoot);
    auto nativeRuntimeMesh = pipeline.LoadModel(nativeMeshRecord->id);
    Require(nativeRuntimeMesh && nativeRuntimeMesh->vertices.size() == 4 && nativeRuntimeMesh->indices.size() == 6);
    auto mesh = pipeline.LoadModel(modelRecord->id);
    Require(mesh && mesh->vertices.size() == 6 && mesh->indices.size() == 6);
    Require(mesh->materialRanges.size() == 1 && mesh->materialRanges[0].materialName == "TestMaterial");
    Require(mesh->materials.size() == 1 && mesh->materials[0].name == "TestMaterial");
    Require(resources.Find<GPlatform::Project::MaterialLibrary>(mesh->materials[0].sourcePath) != nullptr);
    auto loadedMaterial = pipeline.LoadMaterial(std::filesystem::path("Assets") / "quad.mtl");
    Require(loadedMaterial && loadedMaterial->name == "TestMaterial");
    auto loadedMaterialByGuid = pipeline.LoadMaterialById(materialRecord->id);
    Require(loadedMaterialByGuid && loadedMaterialByGuid->name == "TestMaterial");
    Require(resources.Find<GPlatform::Project::TextureAsset>(projectRoot / "Assets" / "pixel.bmp") != nullptr);
    Require(mesh->materials[0].diffuseColor[2] > 0.79f && mesh->materials[0].opacity > 0.74f);
    auto texture = pipeline.LoadTexture(textureRecord->id);
    Require(pipeline.LoadTexture(textureRecord->id) == texture);
    Require(texture && texture->width == 1 && texture->height == 1 && texture->rgba8.size() == 4);
    Require(texture->rgba8[0] > 250 && texture->rgba8[1] == 0 && texture->rgba8[2] == 0 && texture->rgba8[3] == 255);
    GPlatform::Project::AssetRegistry rescanned;
    Require(rescanned.Scan(projectRoot, "Assets"));
    Require(rescanned.FindByPath(std::filesystem::path("Assets") / "quad.obj")->id == modelRecord->id);
    Require(rescanned.FindByPath(std::filesystem::path("Assets") / "quad.obj")->sizeBytes == modelRecord->sizeBytes);
    Require(rescanned.FindByPath(std::filesystem::path("Assets") / "native.gpmesh")->id == nativeMeshRecord->id);

    GPlatform::Project::ProjectManifest cookManifest;
    cookManifest.id = "cook-test-project";
    cookManifest.name = L"Cook test project";
    const auto manifestPath = projectRoot / "CookTest.gproj";
    std::filesystem::create_directories(projectRoot / "Scenes");
    Require(cookManifest.Save(manifestPath));
    GPlatform::Scene::Scene cookScene;
    cookScene.id = "cook-test-scene";
    cookScene.name = L"Main";
    const auto cookEntity = cookScene.world.CreateEntity("Packaged entity");
    cookScene.world.AddComponent<GPlatform::Scene::ModelComponent>(cookEntity,
        GPlatform::Scene::ModelComponent{modelRecord->id});
    Require(GPlatform::Scene::SceneSerializer::Save(cookScene, projectRoot / "Scenes" / "Main.gscene"));
    const auto packagePath = std::filesystem::temp_directory_path() / "gplatform-cook-test.gpack";
    const auto extractedPath = std::filesystem::temp_directory_path() / "gplatform-cook-test-extracted";
    std::filesystem::remove_all(extractedPath, ignored);
    std::string packageError;
    Require(GPlatform::Project::AssetCooker::CookProject(manifestPath, packagePath, &packageError));
    Require(GPlatform::Project::AssetCooker::ExtractPackage(packagePath, extractedPath, &packageError));
    Require(std::filesystem::is_regular_file(extractedPath / "CookTest.gproj"));
    Require(std::filesystem::is_regular_file(extractedPath / ".gplatform-assets"));
    Require(std::filesystem::is_regular_file(extractedPath / "Assets" / "native.gpmesh"));
    Require(std::filesystem::is_regular_file(extractedPath / "Scenes" / "Main.gscene"));
    GPlatform::Project::AssetRegistry packagedRegistry;
    Require(packagedRegistry.Scan(extractedPath, "Assets"));
    const auto* packagedModel = packagedRegistry.FindByPath(std::filesystem::path("Assets") / "quad.obj");
    Require(packagedModel && packagedModel->id == modelRecord->id);
    std::filesystem::remove(packagePath, ignored);
    std::filesystem::remove_all(extractedPath, ignored);

    int entitiesCreated = 0;
    int entitiesDestroyed = 0;
    int componentsChanged = 0;
    events.Subscribe<GPlatform::Scene::EntityCreatedEvent>([&](const auto&) { ++entitiesCreated; });
    events.Subscribe<GPlatform::Scene::EntityDestroyedEvent>([&](const auto&) { ++entitiesDestroyed; });
    events.Subscribe<GPlatform::Scene::ComponentChangedEvent>([&](const auto&) { ++componentsChanged; });
    GPlatform::Scene::World world;
    world.SetEventBus(&events);
    const auto entity = world.CreateEntity("Event entity");
    Require(entitiesCreated == 1 && componentsChanged >= 1);
    struct TestComponent { int value = 3; };
    world.AddComponent<TestComponent>(entity);
    Require(world.RemoveComponent<TestComponent>(entity));
    Require(componentsChanged >= 3);
    Require(world.DestroyEntity(entity));
    Require(entitiesDestroyed == 1);

    // Runtime handles are capabilities, not aliases for reusable numeric IDs.
    // Recreating an explicitly requested ID must never revive a destroyed handle.
    {
        using namespace GPlatform::Scene;
        World identityWorld;
        World foreignWorld;
        constexpr EntityId reusedId = 7001;
        const auto firstId = identityWorld.CreateEntity("First lifetime", reusedId);
        const auto staleHandle = identityWorld.GetHandle(firstId);
        Require(staleHandle && identityWorld.IsAlive(staleHandle));
        Require(identityWorld.FindEntity(staleHandle) != nullptr);
        Require(identityWorld.AddComponent<TestComponent>(staleHandle, TestComponent{41}).value == 41);
        Require(identityWorld.DestroyEntity(staleHandle));
        Require(!identityWorld.IsAlive(staleHandle));
        Require(identityWorld.FindEntity(staleHandle) == nullptr);
        Require(identityWorld.GetComponent<TestComponent>(staleHandle) == nullptr);
        Require(!identityWorld.RemoveComponent<TestComponent>(staleHandle));
        Require(!identityWorld.DestroyEntity(staleHandle));

        const auto secondId = identityWorld.CreateEntity("Second lifetime", reusedId);
        const auto currentHandle = identityWorld.GetHandle(secondId);
        Require(currentHandle && currentHandle.generation != staleHandle.generation);
        Require(!identityWorld.IsAlive(staleHandle));
        Require(identityWorld.FindEntity(staleHandle) == nullptr);
        Require(identityWorld.GetComponent<TransformComponent>(staleHandle) == nullptr);
        Require(identityWorld.IsAlive(currentHandle));
        Require(identityWorld.GetComponent<TransformComponent>(currentHandle) != nullptr);
        Require(!identityWorld.DestroyEntity(staleHandle));
        Require(identityWorld.IsAlive(currentHandle));

        const auto foreignEntity = foreignWorld.CreateEntity("Foreign world", reusedId);
        const auto foreignHandle = foreignWorld.GetHandle(foreignEntity);
        Require(foreignHandle.id == currentHandle.id);
        Require(foreignHandle.generation == currentHandle.generation);
        Require(foreignHandle.world != currentHandle.world);
        Require(!identityWorld.IsAlive(foreignHandle));
        Require(identityWorld.FindEntity(foreignHandle) == nullptr);
        Require(identityWorld.GetComponent<TransformComponent>(foreignHandle) == nullptr);
        Require(!identityWorld.DestroyEntity(foreignHandle));

        bool rejectedStaleMutation = false;
        try { (void)identityWorld.AddComponent<TestComponent>(staleHandle, TestComponent{99}); }
        catch (const std::invalid_argument&) { rejectedStaleMutation = true; }
        Require(rejectedStaleMutation);
        Require(identityWorld.GetComponent<TestComponent>(currentHandle) == nullptr);

        const auto parentId = identityWorld.CreateEntity("Handle parent", 7002);
        const auto parentHandle = identityWorld.GetHandle(parentId);
        Require(identityWorld.SetParent(currentHandle, parentHandle));
        Require(identityWorld.GetParent(currentHandle.id) == parentId);
        Require(!identityWorld.SetParent(currentHandle, foreignHandle));
        Require(!identityWorld.SetParent(staleHandle, parentHandle));
        Require(identityWorld.SetParent(currentHandle, {}));
        Require(identityWorld.GetParent(currentHandle.id) == 0);
        Require(identityWorld.DestroyEntity(currentHandle));
    }

    // Hierarchy and object-context operations must preserve real ECS relationships
    // and copy serialized audio settings without sharing component storage.
    GPlatform::Scene::World contextWorld;
    const auto contextParent = contextWorld.CreateEntity("Context parent");
    const auto contextChild = contextWorld.CreateEntity("Context child");
    Require(contextWorld.SetParent(contextChild, contextParent));
    Require(contextWorld.GetParent(contextChild) == contextParent);
    Require(contextWorld.GetChildren(contextParent).size() == 1);
    Require(!contextWorld.SetParent(contextParent, contextChild));
    GPlatform::Scene::AudioSourceComponent contextAudio;
    GPlatform::Scene::AudioSourceSettings contextSource;
    contextSource.sourceId = "context_source";
    contextSource.assetGuid = "audio-guid-context";
    contextSource.bus = "Master";
    contextSource.volume = 0.65f;
    contextSource.spatialized = true;
    contextAudio.sources.push_back(contextSource);
    contextWorld.AddComponent<GPlatform::Scene::AudioSourceComponent>(contextChild, contextAudio);
    struct SnapshotProbeComponent { int value = 0; };
    contextWorld.AddComponent<SnapshotProbeComponent>(contextChild, SnapshotProbeComponent{37});
    const auto contextDuplicate = contextWorld.CreateEntity("Context child Copy");
    Require(contextWorld.CopyEntityComponentsTo(contextChild, contextWorld, contextDuplicate));
    Require(contextWorld.SetParent(contextDuplicate, contextParent));
    auto* duplicateAudio = contextWorld.GetComponent<GPlatform::Scene::AudioSourceComponent>(contextDuplicate);
    Require(duplicateAudio && duplicateAudio->sources.size() == 1);
    Require(duplicateAudio->sources.front().assetGuid == "audio-guid-context");
    Require(contextWorld.GetComponent<SnapshotProbeComponent>(contextDuplicate)->value == 37);
    duplicateAudio->sources.front().volume = 0.2f;
    contextWorld.GetComponent<SnapshotProbeComponent>(contextDuplicate)->value = 99;
    Require(contextWorld.GetComponent<GPlatform::Scene::AudioSourceComponent>(contextChild)->sources.front().volume == 0.65f);

    GPlatform::Scene::World componentSnapshot;
    const auto snapshotEntity = componentSnapshot.CreateEntity("Component snapshot", contextChild);
    Require(contextWorld.CopyEntityComponentsTo(contextChild, componentSnapshot, snapshotEntity));
    Require(contextWorld.ReplaceEntityComponentsFrom(contextDuplicate, componentSnapshot, snapshotEntity));
    Require(contextWorld.GetComponent<GPlatform::Scene::AudioSourceComponent>(contextDuplicate)->sources.front().volume == 0.65f);
    Require(contextWorld.GetComponent<SnapshotProbeComponent>(contextDuplicate)->value == 37);
    Require(contextWorld.SetParent(contextDuplicate, 0));
    Require(contextWorld.GetParent(contextDuplicate) == 0);

    GPlatform::Scene::World hierarchySnapshot;
    const auto savedParent = hierarchySnapshot.CreateEntity("Context parent", contextParent);
    const auto savedChild = hierarchySnapshot.CreateEntity("Context child", contextChild);
    Require(contextWorld.CopyEntityComponentsTo(contextParent, hierarchySnapshot, savedParent));
    Require(contextWorld.CopyEntityComponentsTo(contextChild, hierarchySnapshot, savedChild));
    Require(hierarchySnapshot.SetParent(savedChild, savedParent));
    Require(contextWorld.DestroyEntity(contextParent));
    Require(!contextWorld.FindEntity(contextChild));
    Require(contextWorld.FindEntity(contextDuplicate) != nullptr);
    const auto restoredParent = contextWorld.CreateEntity("Context parent", contextParent);
    const auto restoredChild = contextWorld.CreateEntity("Context child", contextChild);
    Require(hierarchySnapshot.CopyEntityComponentsTo(savedParent, contextWorld, restoredParent));
    Require(hierarchySnapshot.CopyEntityComponentsTo(savedChild, contextWorld, restoredChild));
    Require(contextWorld.SetParent(restoredChild, restoredParent));
    Require(contextWorld.GetParent(restoredChild) == restoredParent);
    Require(contextWorld.GetComponent<SnapshotProbeComponent>(restoredChild)->value == 37);

    // Archetype grouping must migrate entities on composition changes and drive queries.
    {
        struct ArchetypePosition { int value = 0; };
        struct ArchetypeVelocity { int value = 0; };
        GPlatform::Scene::World archetypeWorld;
        const auto first = archetypeWorld.CreateEntity("Archetype A");
        const auto second = archetypeWorld.CreateEntity("Archetype A peer");
        Require(archetypeWorld.ArchetypeCount() == 1);
        Require(archetypeWorld.ArchetypeEntityCount(first) == 2);
        archetypeWorld.AddComponent<ArchetypePosition>(first, ArchetypePosition{10});
        Require(archetypeWorld.ArchetypeCount() == 2);
        Require(archetypeWorld.ArchetypeEntityCount(first) == 1);
        Require(archetypeWorld.ArchetypeEntityCount(second) == 1);
        archetypeWorld.AddComponent<ArchetypeVelocity>(first, ArchetypeVelocity{20});
        Require(archetypeWorld.ArchetypeCount() == 2);
        std::size_t positionMatches = 0;
        archetypeWorld.ForEach<ArchetypePosition>([&](const auto id, ArchetypePosition& position)
        {
            Require(id == first && position.value == 10);
            ++positionMatches;
        });
        Require(positionMatches == 1);
        std::size_t joinedMatches = 0;
        archetypeWorld.ForEach<ArchetypePosition, ArchetypeVelocity>(
            [&](const auto id, ArchetypePosition& position, ArchetypeVelocity& velocity)
            {
                Require(id == first && velocity.value == position.value * 2);
                ++joinedMatches;
            });
        Require(joinedMatches == 1);
        Require(archetypeWorld.RemoveComponent<ArchetypePosition>(first));
        Require(archetypeWorld.ArchetypeCount() == 2);
        positionMatches = 0;
        archetypeWorld.ForEach<ArchetypePosition>([&](const auto, ArchetypePosition&) { ++positionMatches; });
        Require(positionMatches == 0);
        Require(archetypeWorld.DestroyEntity(first));
        Require(archetypeWorld.ArchetypeEntityCount(first) == 0);
        Require(archetypeWorld.ArchetypeCount() == 1);
        Require(archetypeWorld.ArchetypeEntityCount(second) == 1);
    }

    // Sparse-set component storage must keep dense rows and sparse lookup indices coherent.
    {
        struct SparseSetProbe { int value = 0; };
        GPlatform::Scene::World sparseWorld;
        sparseWorld.ReserveEntities(8);
        sparseWorld.ReserveComponents<SparseSetProbe>(8);
        const auto a = sparseWorld.CreateEntity("Sparse A");
        const auto b = sparseWorld.CreateEntity("Sparse B");
        const auto c = sparseWorld.CreateEntity("Sparse C");
        sparseWorld.AddComponent<SparseSetProbe>(a, SparseSetProbe{11});
        sparseWorld.AddComponent<SparseSetProbe>(b, SparseSetProbe{22});
        sparseWorld.AddComponent<SparseSetProbe>(c, SparseSetProbe{33});
        Require(sparseWorld.ComponentCount<SparseSetProbe>() == 3);
        Require(sparseWorld.GetComponent<SparseSetProbe>(a)->value == 11);
        Require(sparseWorld.GetComponent<SparseSetProbe>(b)->value == 22);
        Require(sparseWorld.GetComponent<SparseSetProbe>(c)->value == 33);

        // Replacing an existing component must update its row, not create a duplicate.
        sparseWorld.AddComponent<SparseSetProbe>(b, SparseSetProbe{222});
        Require(sparseWorld.ComponentCount<SparseSetProbe>() == 3);
        Require(sparseWorld.GetComponent<SparseSetProbe>(b)->value == 222);

        // Removing a non-tail row uses swap-remove; the moved entity's sparse index
        // must be repaired so lookups and archetype queries still resolve correctly.
        Require(sparseWorld.RemoveComponent<SparseSetProbe>(b));
        Require(sparseWorld.ComponentCount<SparseSetProbe>() == 2);
        Require(sparseWorld.GetComponent<SparseSetProbe>(b) == nullptr);
        Require(sparseWorld.GetComponent<SparseSetProbe>(a)->value == 11);
        Require(sparseWorld.GetComponent<SparseSetProbe>(c)->value == 33);
        std::size_t remaining = 0;
        sparseWorld.ForEach<SparseSetProbe>([&](const auto id, SparseSetProbe& value)
        {
            Require((id == a && value.value == 11) || (id == c && value.value == 33));
            ++remaining;
        });
        Require(remaining == 2);
        Require(sparseWorld.DestroyEntity(a));
        Require(sparseWorld.ComponentCount<SparseSetProbe>() == 1);
        Require(sparseWorld.GetComponent<SparseSetProbe>(c)->value == 33);
    }

    // Multi-condition entity queries combine required/excluded components and value predicates.
    {
        struct QueryHealth { int value = 0; };
        struct QueryTeam { int value = 0; };
        struct QueryDisabled {};
        GPlatform::Scene::World queryWorld;
        const auto alpha = queryWorld.CreateEntity("Alpha");
        const auto bravo = queryWorld.CreateEntity("Bravo");
        const auto charlie = queryWorld.CreateEntity("Charlie");
        const auto delta = queryWorld.CreateEntity("Delta");
        queryWorld.AddComponent<QueryHealth>(alpha, QueryHealth{90});
        queryWorld.AddComponent<QueryTeam>(alpha, QueryTeam{1});
        queryWorld.AddComponent<QueryHealth>(bravo, QueryHealth{35});
        queryWorld.AddComponent<QueryTeam>(bravo, QueryTeam{1});
        queryWorld.AddComponent<QueryHealth>(charlie, QueryHealth{80});
        queryWorld.AddComponent<QueryTeam>(charlie, QueryTeam{2});
        queryWorld.AddComponent<QueryDisabled>(charlie);
        queryWorld.AddComponent<QueryHealth>(delta, QueryHealth{100});
        queryWorld.AddComponent<QueryTeam>(delta, QueryTeam{1});
        queryWorld.FindEntity(bravo)->enabled = false;

        auto healthyTeamOne = queryWorld.Query()
            .With<QueryHealth>()
            .With<QueryTeam>()
            .Without<QueryDisabled>()
            .Where<QueryHealth>([](const QueryHealth& health) { return health.value >= 50; })
            .Where<QueryTeam>([](const QueryTeam& team) { return team.value == 1; })
            .WhereEntity([](const GPlatform::Scene::Entity& entity) { return entity.enabled; });

        Require(healthyTeamOne.Count() == 2);
        const auto matches = healthyTeamOne.ToVector();
        Require(matches.size() == 2);
        Require(std::find(matches.begin(), matches.end(), alpha) != matches.end());
        Require(std::find(matches.begin(), matches.end(), delta) != matches.end());
        std::size_t visited = 0;
        Require(healthyTeamOne.Each([&](const auto id)
        {
            Require(id == alpha || id == delta);
            ++visited;
        }) == 2);
        Require(visited == 2);
        Require(queryWorld.Query().Count() == 4);

        // Queries are evaluated against current component composition, not a stale snapshot.
        Require(queryWorld.RemoveComponent<QueryDisabled>(charlie));
        Require(queryWorld.AddComponent<QueryTeam>(charlie, QueryTeam{1}).value == 1);
        Require(healthyTeamOne.Count() == 3);
        Require(queryWorld.Query().With<QueryDisabled>().Without<QueryDisabled>().Count() == 0);
        Require(queryWorld.Query().With<QueryHealth>().Where<QueryHealth>(
            [](const QueryHealth& health) { return health.value > 200; }).Empty());
    }

    // Structural mutations requested during system iteration are committed at
    // the scheduler post-update safe point, in submission order.
    {
        struct DeferredProbe { int role = 0; };
        GPlatform::Scene::World commandWorld;
        const auto original = commandWorld.CreateEntity("Original");
        commandWorld.AddComponent<DeferredProbe>(original, DeferredProbe{0});
        const auto originalHandle = commandWorld.GetHandle(original);
        GPlatform::Scene::StructuralChangeCommandBuffer commands(commandWorld);
        GPlatform::Core::SystemScheduler scheduler;
        Require(scheduler.Register("structural-mutator", [&](double)
        {
            std::size_t visited = 0;
            commandWorld.ForEach<DeferredProbe>([&](auto id, DeferredProbe&)
            {
                Require(id == original);
                Require(commands.DestroyEntity(originalHandle));
                ++visited;
            });
            Require(visited == 1);
            // These entities and their components do not exist until Flush().
            const auto parent = commands.CreateEntity("Deferred parent");
            const auto child = commands.CreateEntity("Deferred child");
            Require(parent && child);
            Require(commands.AddComponent<DeferredProbe>(parent, DeferredProbe{1}));
            Require(commands.AddComponent<DeferredProbe>(child, DeferredProbe{2}));
            Require(commands.SetParent(child, parent));
            Require(commandWorld.EntityCount() == 1);
            Require(commandWorld.GetComponent<DeferredProbe>(original) != nullptr);
            return true;
        }));
        Require(scheduler.Tick(0.016, [&]
        {
            const auto report = commands.Flush();
            Require(report.submitted == 6 && report.applied == 6 && report.failed == 0);
            return report.Succeeded();
        }));
        Require(commands.PendingCount() == 0);
        Require(commands.LastReport().Succeeded());
        Require(commandWorld.EntityCount() == 2);
        Require(commandWorld.GetComponent<DeferredProbe>(original) == nullptr);
        EntityId parentId = 0;
        EntityId childId = 0;
        commandWorld.ForEach<DeferredProbe>([&](auto id, DeferredProbe& value)
        {
            if (value.role == 1) parentId = id;
            if (value.role == 2) childId = id;
        });
        Require(parentId != 0 && childId != 0);
        Require(commandWorld.GetParent(childId) == parentId);
        Require(scheduler.LastReport().structuralChangesApplied);

        // Invalid commands are isolated; subsequent valid commands still apply.
        const auto stale = originalHandle;
        Require(commands.DestroyEntity(stale));
        const auto survivor = commands.CreateEntity("Survivor after rejected command");
        Require(static_cast<bool>(survivor));
        const auto failedBatch = commands.Flush();
        Require(failedBatch.submitted == 2 && failedBatch.failed == 1 && failedBatch.applied == 1);
        Require(commandWorld.EntityCount() == 3);
        Require(!failedBatch.Succeeded());

        // Tickets are batch-scoped: a ticket retained from a previous flush
        // cannot alias a newly-created entity at the same ticket index.
        const auto freshTicket = commands.CreateEntity("Fresh batch entity");
        Require(commands.AddComponent<DeferredProbe>(survivor, DeferredProbe{99}));
        Require(commands.AddComponent<DeferredProbe>(freshTicket, DeferredProbe{3}));
        const auto ticketBatch = commands.Flush();
        Require(ticketBatch.submitted == 3 && ticketBatch.applied == 2 && ticketBatch.failed == 1);
        Require(static_cast<bool>(freshTicket));
        Require(commandWorld.EntityCount() == 4);

        // Component replacement/removal and entity removal are also deferred.
        const auto currentHandle = commandWorld.GetHandle(parentId);
        Require(commands.AddComponent<DeferredProbe>(currentHandle, DeferredProbe{10}));
        Require(commands.RemoveComponent<DeferredProbe>(currentHandle));
        Require(commands.DestroyEntity(currentHandle));
        const auto finalBatch = commands.Flush();
        Require(finalBatch.Succeeded() && finalBatch.applied == 3);
        Require(commandWorld.FindEntity(parentId) == nullptr);
        Require(commandWorld.FindEntity(childId) == nullptr);
    }

    // ECS change journal: readers consume only new mutations through independent cursors.
    {
        using namespace GPlatform::Scene;
        struct TrackedValue { int value = 0; };
        World tracked;
        const auto entity = tracked.CreateEntity("Tracked entity");
        const auto initialCursor = tracked.GetChangeCursor();
        tracked.AddComponent<TrackedValue>(entity, TrackedValue{1});
        tracked.UpdateComponent<TrackedValue>(entity, [](TrackedValue& value) { value.value = 2; });
        tracked.MarkComponentChanged<TrackedValue>(entity);
        tracked.NotifyEntityChanged(entity);

        const auto firstBatch = tracked.ReadChangesSince(initialCursor);
        Require(firstBatch.complete && firstBatch.changes.size() == 4);
        Require(firstBatch.changes[0].kind == WorldChangeKind::ComponentCreated);
        Require(firstBatch.changes[1].kind == WorldChangeKind::ComponentUpdated);
        Require(firstBatch.changes[2].kind == WorldChangeKind::ComponentUpdated);
        Require(firstBatch.changes[3].kind == WorldChangeKind::EntityUpdated);
        Require(firstBatch.nextCursor == tracked.GetChangeCursor());

        const auto secondReader = tracked.ReadChangesSince(initialCursor, 2);
        Require(secondReader.changes.size() == 2);
        Require(secondReader.nextCursor == firstBatch.changes[1].sequence);
        Require(tracked.AcknowledgeChangesThrough(firstBatch.nextCursor));
        Require(tracked.ReadChangesSince(firstBatch.nextCursor).changes.empty());
        Require(!tracked.AcknowledgeChangesThrough(tracked.GetChangeCursor() + 1));

        const auto beforeDestroy = tracked.GetChangeCursor();
        Require(tracked.DestroyEntity(entity));
        const auto destroyedBatch = tracked.ReadChangesSince(beforeDestroy);
        Require(destroyedBatch.complete && destroyedBatch.changes.size() == 3);
        Require(destroyedBatch.changes[0].kind == WorldChangeKind::ComponentDestroyed);
        Require(destroyedBatch.changes[1].kind == WorldChangeKind::ComponentDestroyed);
        Require(destroyedBatch.changes[2].kind == WorldChangeKind::EntityDestroyed);
        Require(tracked.AcknowledgeChangesThrough(destroyedBatch.nextCursor));
        const auto expired = tracked.ReadChangesSince(0);
        Require(!expired.complete && expired.changes.empty());
    }

    // Dense ECS regression: indexed lookup, sparse component membership, query iteration,
    // and swap-removal must remain correct with thousands of live entities.
    struct PositionTag { int value = 0; };
    struct VelocityTag { int value = 0; };
    GPlatform::Scene::World largeWorld;
    largeWorld.ReserveEntities(4096);
    std::vector<GPlatform::Scene::EntityId> largeIds;
    largeIds.reserve(4096);
    for (int i = 0; i < 4096; ++i)
    {
        const auto id = largeWorld.CreateEntity("Bulk entity");
        largeIds.push_back(id);
        if ((i % 2) == 0) largeWorld.AddComponent<PositionTag>(id, PositionTag{i});
        if ((i % 4) == 0) largeWorld.AddComponent<VelocityTag>(id, VelocityTag{i * 2});
    }
    Require(largeWorld.EntityCount() == 4096);
    for (const auto id : largeIds) Require(largeWorld.FindEntity(id) != nullptr);
    std::size_t positionCount = 0;
    largeWorld.ForEach<PositionTag>([&](const auto, PositionTag& position)
    {
        Require(position.value >= 0 && position.value < 4096);
        ++positionCount;
    });
    Require(positionCount == 2048);
    std::size_t joinedCount = 0;
    largeWorld.ForEach<PositionTag, VelocityTag>([&](const auto, PositionTag& position, VelocityTag& velocity)
    {
        Require(velocity.value == position.value * 2);
        ++joinedCount;
    });
    Require(joinedCount == 1024);
    const auto removedId = largeIds[17];
    Require(largeWorld.DestroyEntity(removedId));
    Require(largeWorld.FindEntity(removedId) == nullptr);
    Require(largeWorld.EntityCount() == 4095);
    Require(!largeWorld.DestroyEntity(removedId));
    for (std::size_t i = 0; i < largeIds.size(); ++i)
        if (i != 17) Require(largeWorld.FindEntity(largeIds[i]) != nullptr);
    std::filesystem::remove_all(projectRoot, ignored);

    int scenesActivated = 0;
    int scenesSaved = 0;
    int scenesClosed = 0;
    events.Subscribe<GPlatform::Scene::SceneActivatedEvent>([&](const auto&) { ++scenesActivated; });
    events.Subscribe<GPlatform::Scene::SceneSavedEvent>([&](const auto&) { ++scenesSaved; });
    events.Subscribe<GPlatform::Scene::SceneClosedEvent>([&](const auto&) { ++scenesClosed; });
    GPlatform::Scene::SceneManager scenes;
    scenes.SetEventBus(&events);
    auto& activeScene = scenes.NewScene(L"Core integration test");
    const auto persistedEntity = activeScene.world.CreateEntity("Persisted entity");
    activeScene.world.AddComponent<GPlatform::Scene::ModelComponent>(persistedEntity,
        GPlatform::Scene::ModelComponent{"asset-guid-123"});
    activeScene.world.AddComponent<GPlatform::Scene::MaterialComponent>(persistedEntity,
        GPlatform::Scene::MaterialComponent{"material-guid-456"});
    activeScene.world.AddComponent<GPlatform::Scene::TextureComponent>(persistedEntity,
        GPlatform::Scene::TextureComponent{"texture-guid-789"});
    const auto scenePath = std::filesystem::temp_directory_path() / "gplatform-scene-manager-test.gscene";
    Require(scenes.SaveCurrentSceneAs(scenePath));
    Require(scenesActivated == 1 && scenesSaved == 1);
    Require(scenes.OpenScene(scenePath));
    Require(scenesActivated == 2 && scenes.GetCurrentScene()->world.GetEntities().size() == 1);
    const auto loadedEntity = scenes.GetCurrentScene()->world.GetEntities().front().id;
    const auto* loadedModel = scenes.GetCurrentScene()->world.GetComponent<GPlatform::Scene::ModelComponent>(loadedEntity);
    Require(loadedModel && loadedModel->assetGuid == "asset-guid-123");
    const auto* loadedMaterialComponent = scenes.GetCurrentScene()->world.GetComponent<GPlatform::Scene::MaterialComponent>(loadedEntity);
    const auto* loadedTextureComponent = scenes.GetCurrentScene()->world.GetComponent<GPlatform::Scene::TextureComponent>(loadedEntity);
    Require(loadedMaterialComponent && loadedMaterialComponent->assetGuid == "material-guid-456");
    Require(loadedTextureComponent && loadedTextureComponent->assetGuid == "texture-guid-789");
    scenes.Close();
    Require(scenesClosed == 1 && scenes.GetCurrentScene() == nullptr);
    std::filesystem::remove(scenePath, ignored);


    // Central configuration schema: defaults, strict types, ranges, enums and transactional loads.
    {
        using namespace GPlatform::Core;
        auto schema = std::make_shared<ConfigurationSchema>();
        std::string schemaError;
        ConfigurationSettingDefinition volume;
        volume.key = "audio.master_volume";
        volume.type = ConfigurationValueType::Number;
        volume.defaultValue = "0.8";
        volume.minimum = 0.0;
        volume.maximum = 1.0;
        Require(schema->Register(volume, &schemaError));
        ConfigurationSettingDefinition workers;
        workers.key = "runtime.workers";
        workers.type = ConfigurationValueType::Integer;
        workers.defaultValue = "4";
        workers.minimum = 1;
        workers.maximum = 64;
        workers.required = true;
        Require(schema->Register(workers, &schemaError));
        ConfigurationSettingDefinition backend;
        backend.key = "renderer.backend";
        backend.type = ConfigurationValueType::Enumeration;
        backend.defaultValue = "d3d11";
        backend.allowedValues = {"d3d11", "software"};
        Require(schema->Register(backend, &schemaError));
        ConfigurationSettingDefinition vsync;
        vsync.key = "renderer.vsync";
        vsync.type = ConfigurationValueType::Boolean;
        vsync.defaultValue = "true";
        Require(schema->Register(vsync, &schemaError));
        ConfigurationSettingDefinition profileName;
        profileName.key = "profile.name";
        profileName.type = ConfigurationValueType::String;
        profileName.defaultValue = "Default";
        profileName.minLength = 2;
        profileName.maxLength = 24;
        Require(schema->Register(profileName, &schemaError));
        Require(schema->Count() == 5);
        Require(!schema->Register(volume, &schemaError));
        Configuration settings;
        std::vector<ConfigurationValidationIssue> issues;
        Require(settings.AttachSchema(schema, true, &issues));
        Require(settings.Get("audio.master_volume") == "0.8");
        Require(settings.GetInt("runtime.workers", 0) == 4);
        Require(settings.GetBool("renderer.vsync", false));
        Require(settings.Get("renderer.backend") == "d3d11");
        Require(settings.Set("audio.master_volume", "0.45"));
        Require(!settings.Set("audio.master_volume", "1.5"));
        Require(!settings.Set("runtime.workers", "4.5"));
        Require(!settings.Set("renderer.backend", "vulkan"));
        Require(!settings.Set("renderer.vsync", "sometimes"));
        Require(!settings.Set("profile.name", "X"));
        Require(settings.Set("profile.name", "Studio"));
        Require(settings.Set("legacy.unregistered", "kept"));
        Require(settings.Validate(issues) && issues.empty());

        const auto invalidConfigPath = std::filesystem::temp_directory_path() / "gplatform-invalid-schema.cfg";
        {
            std::ofstream invalidOutput(invalidConfigPath, std::ios::trunc);
            invalidOutput << "audio.master_volume = 0.25\n";
            invalidOutput << "runtime.workers = 0\n";
        }
        const auto previousVolume = settings.Get("audio.master_volume");
        Require(!settings.Load(invalidConfigPath));
        Require(settings.Get("audio.master_volume") == previousVolume);
        std::filesystem::remove(invalidConfigPath, ignored);

        const auto validConfigPath = std::filesystem::temp_directory_path() / "gplatform-valid-schema.cfg";
        {
            std::ofstream validOutput(validConfigPath, std::ios::trunc);
            validOutput << "audio.master_volume = 0.25\n";
            validOutput << "runtime.workers = 8\n";
            validOutput << "renderer.backend = software\n";
            validOutput << "renderer.vsync = off\n";
        }
        Require(settings.Load(validConfigPath));
        Require(settings.Get("audio.master_volume") == "0.25");
        Require(settings.GetInt("runtime.workers", 0) == 8);
        Require(settings.Get("renderer.backend") == "software");
        Require(!settings.GetBool("renderer.vsync", true));
        Require(settings.Save(validConfigPath));
        std::filesystem::remove(validConfigPath, ignored);

        Require(settings.Set("audio.master_volume", "0.7"));
        Require(settings.ApplyDefaults());
        Require(settings.Get("audio.master_volume") == "0.7");
        Require(settings.Get("renderer.backend") == "d3d11");
    }

    const auto configPath = std::filesystem::temp_directory_path() / "gplatform-core-test.cfg";
    GPlatform::Core::Configuration config;
    config.Set("renderer.vsync", "true");
    config.Set("workers", "4");
    Require(config.Save(configPath));
    GPlatform::Core::Configuration loaded;
    loaded.Set("defaults.preserved", "yes");
    Require(loaded.Load(configPath));
    Require(loaded.GetBool("renderer.vsync", false));
    Require(loaded.GetInt("workers", 0) == 4);
    Require(loaded.GetBool("defaults.preserved", false));
    std::filesystem::remove(configPath, ignored);

    // Versioned ECS archive: entity identity/name/enabled state, hierarchy,
    // built-in transform and explicitly registered component payloads round-trip.
    {
        using namespace GPlatform::Scene;
        WorldSerializer serializer;
        serializer.RegisterCoreComponents();
        serializer.Register<ModelComponent>("gplatform.model", 1,
            [](std::ostream& out, const ModelComponent& value) {
                const auto size = static_cast<std::uint32_t>(value.assetGuid.size());
                out.write(reinterpret_cast<const char*>(&size), sizeof(size));
                out.write(value.assetGuid.data(), static_cast<std::streamsize>(size));
            },
            [](std::istream& in, std::uint32_t) {
                std::uint32_t size = 0;
                in.read(reinterpret_cast<char*>(&size), sizeof(size));
                if (!in || size > 1024 * 1024) throw std::runtime_error("Invalid model GUID");
                ModelComponent value;
                value.assetGuid.resize(size);
                in.read(value.assetGuid.data(), static_cast<std::streamsize>(size));
                if (!in) throw std::runtime_error("Truncated model GUID");
                return value;
            });

        World source;
        const auto parent = source.CreateEntity("Parent entity");
        const auto child = source.CreateEntity("Child entity");
        source.FindEntity(child)->enabled = false;
        Require(source.SetParent(child, parent));
        source.AddComponent<ModelComponent>(child, ModelComponent{"asset://soldier/alpha"});
        Require(source.UpdateComponent<TransformComponent>(child, [](TransformComponent& transform) {
            transform.position[0] = 12.5f;
            transform.scale[1] = 1.75f;
        }));

        std::stringstream archive(std::ios::in | std::ios::out | std::ios::binary);
        std::string serializationError;
        Require(serializer.Save(source, archive, &serializationError));
        World restored;
        GPlatform::Core::EventBus persistenceEvents;
        restored.SetEventBus(&persistenceEvents);
        archive.seekg(0);
        Require(serializer.Load(restored, archive, &serializationError));
        Require(restored.EntityCount() == 2);
        Require(restored.GetEventBus() == &persistenceEvents);
        Require(restored.FindEntity(child) && restored.FindEntity(child)->name == "Child entity");
        Require(!restored.FindEntity(child)->enabled);
        Require(restored.GetParent(child) == parent);
        const auto* model = restored.GetComponent<ModelComponent>(child);
        Require(model && model->assetGuid == "asset://soldier/alpha");
        const auto* transform = restored.GetComponent<TransformComponent>(child);
        Require(transform && std::abs(transform->position[0] - 12.5f) < 0.0001f);
        Require(transform && std::abs(transform->scale[1] - 1.75f) < 0.0001f);

        const auto beforeFailedLoad = restored.EntityCount();
        std::stringstream invalidArchive("not-an-ecs-archive", std::ios::in | std::ios::binary);
        Require(!serializer.Load(restored, invalidArchive, &serializationError));
        Require(restored.EntityCount() == beforeFailedLoad);
    }

    CoUninitialize();
    return 0;
}
