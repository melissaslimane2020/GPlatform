#include "CookerSubsystemAdapter.hpp"
#include "PlayerSubsystemAdapter.hpp"
#include "RuntimeSubsystemAdapter.hpp"
#include "SceneSubsystemAdapter.hpp"
#include "ResourceSubsystemAdapter.hpp"
#include "RendererSubsystemAdapter.hpp"
#include "PlatformSubsystemAdapter.hpp"
#include "PluginSubsystemAdapter.hpp"
#include "AudioSubsystemAdapter.hpp"

#include "GPlatform/Project/ProjectManifest.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <memory>
#include <thread>

int main()
{
    using namespace GPlatform;
    using namespace GPlatform::Subsystems;
    using namespace GPlatform::Subsystems::Integrations;

    {
        SubsystemRegistry registry;
        auto runtime = std::make_shared<Runtime::GameRuntime>();
        auto input = std::make_shared<Input::InputSystem>();
        auto host = std::make_shared<Player::PlayerHost>(runtime, input);

        RuntimeSubsystemOptions runtimeOptions;
        runtimeOptions.contentPath = std::filesystem::path{"missing-player-runtime-scene.gscene"};
        assert(RuntimeSubsystemAdapter::Register(registry, runtime, input, runtimeOptions));

        PlayerSubsystemOptions playerOptions;
        playerOptions.instance = GetModuleHandleW(nullptr);
        playerOptions.runtime = runtime;
        playerOptions.input = input;
        playerOptions.runtimeSubsystemId = runtimeOptions.id;
        assert(PlayerSubsystemAdapter::Register(registry, host, playerOptions));

        LifecycleOrchestrator lifecycle{registry};
        const auto initialized = lifecycle.Initialize("windows");
        assert(!initialized);
        assert(!host->IsInitialized());
        assert(host->Window() == nullptr);
        assert(runtime->GetState() == Runtime::GameRuntimeState::Uninitialized);
    }

    {
        SubsystemRegistry registry;
        auto runtime = std::make_shared<Runtime::GameRuntime>();
        auto input = std::make_shared<Input::InputSystem>();
        RuntimeSubsystemOptions options;
        options.contentPath = std::filesystem::path{"missing-runtime-scene.gscene"};
        assert(RuntimeSubsystemAdapter::Register(registry, runtime, input, options));
        LifecycleOrchestrator lifecycle{registry};
        const auto initialized = lifecycle.Initialize("windows");
        assert(!initialized);
        assert(runtime->GetState() == Runtime::GameRuntimeState::Uninitialized);
    }


    {
        const auto scenePath = std::filesystem::temp_directory_path() /
            (L"GPlatformRuntimeAdapter-" + std::to_wstring(GetCurrentProcessId()) + L".gscene");
        std::error_code cleanupError;
        Scene::Scene scene;
        assert(Scene::SceneSerializer::Save(scene, scenePath));

        SubsystemRegistry registry;
        auto runtime = std::make_shared<Runtime::GameRuntime>();
        auto input = std::make_shared<Input::InputSystem>();
        RuntimeSubsystemOptions options;
        options.contentPath = scenePath;
        assert(RuntimeSubsystemAdapter::Register(registry, runtime, input, options));

        LifecycleOrchestrator lifecycle{registry};
        assert(lifecycle.Initialize("windows"));
        assert(runtime->GetState() == Runtime::GameRuntimeState::SceneLoaded);
        assert(lifecycle.Start());
        assert(runtime->GetState() == Runtime::GameRuntimeState::Playing);
        assert(lifecycle.Stop());
        assert(runtime->GetState() == Runtime::GameRuntimeState::SceneLoaded);
        assert(lifecycle.Shutdown());
        assert(runtime->GetState() == Runtime::GameRuntimeState::Uninitialized);
        std::filesystem::remove(scenePath, cleanupError);
    }

    {
        SubsystemRegistry registry;
        CookerJobOptions options;
        options.manifestPath = std::filesystem::temp_directory_path() / "gplatform-missing-project.gproj";
        options.packagePath = std::filesystem::temp_directory_path() / "gplatform-test-output.gpack";
        auto job = std::make_shared<CookerJob>(options);
        assert(CookerSubsystemAdapter::Register(registry, job));
        LifecycleOrchestrator lifecycle{registry};
        const auto initialized = lifecycle.Initialize("windows");
        assert(!initialized);
        const auto snapshot = job->Snapshot();
        assert(snapshot.state == CookerJobState::Failed);
        assert(!snapshot.error.empty());
    }


    {
        const auto base = std::filesystem::temp_directory_path() /
            (L"GPlatformCookerAdapter-" + std::to_wstring(GetCurrentProcessId()));
        const auto projectRoot = base / L"Project";
        const auto manifestPath = projectRoot / L"Project.gproj";
        const auto packagePath = base / L"Project.gpack";
        const auto extractedPath = base / L"Extracted";
        std::error_code cleanupError;
        std::filesystem::remove_all(base, cleanupError);
        std::filesystem::create_directories(projectRoot / L"Assets");
        std::filesystem::create_directories(projectRoot / L"Scenes");
        std::filesystem::create_directories(projectRoot / L"Timelines");

        Project::ProjectManifest manifest;
        manifest.id = "subsystem-adapter-cooker-test";
        manifest.name = L"Subsystem Adapter Cooker Test";
        manifest.startTimeline = L"Timelines/Main.gtimeline";
        assert(manifest.Save(manifestPath));
        Timeline::TimelineEngine timeline;
        assert(Timeline::TimelineSerializer::Save(timeline, projectRoot / L"Timelines" / L"Main.gtimeline"));
        Scene::Scene scene;
        assert(Scene::SceneSerializer::Save(scene, projectRoot / L"Scenes" / L"Main.gscene"));

        SubsystemRegistry registry;
        auto job = std::make_shared<CookerJob>(CookerJobOptions{manifestPath, packagePath});
        assert(CookerSubsystemAdapter::Register(registry, job));
        LifecycleOrchestrator lifecycle{registry};
        assert(lifecycle.Initialize("windows"));
        assert(job->Snapshot().state == CookerJobState::Ready);
        assert(lifecycle.Start());

        for (int attempt = 0; attempt < 1000; ++attempt)
        {
            const auto snapshot = job->Snapshot();
            if (snapshot.state != CookerJobState::Running) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        const auto completed = job->Snapshot();
        assert(completed.state == CookerJobState::Succeeded);
        assert(std::filesystem::is_regular_file(packagePath));
        assert(Project::AssetCooker::ExtractPackage(packagePath, extractedPath));
        assert(std::filesystem::is_regular_file(extractedPath / L"Project.gproj"));
        assert(std::filesystem::is_regular_file(extractedPath / L"GPlatformExportManifest.json"));
        assert(lifecycle.Stop());
        assert(lifecycle.Shutdown());
        assert(job->Snapshot().state == CookerJobState::Shutdown);

        // The production Runtime adapter must accept the exact package produced
        // by the Cooker adapter, verify its embedded export manifest, and load it.
        {
            SubsystemRegistry runtimeRegistry;
            auto runtime = std::make_shared<Runtime::GameRuntime>();
            auto input = std::make_shared<Input::InputSystem>();
            RuntimeSubsystemOptions runtimeOptions;
            runtimeOptions.contentPath = packagePath;
            assert(RuntimeSubsystemAdapter::Register(runtimeRegistry, runtime, input, runtimeOptions));
            LifecycleOrchestrator runtimeLifecycle{runtimeRegistry};
            assert(runtimeLifecycle.Initialize("windows"));
            assert(runtime->GetState() == Runtime::GameRuntimeState::SceneLoaded);
            assert(runtimeLifecycle.Start());
            assert(runtime->GetState() == Runtime::GameRuntimeState::Playing);
            assert(runtimeLifecycle.Stop());
            assert(runtimeLifecycle.Shutdown());
            assert(runtime->GetState() == Runtime::GameRuntimeState::Uninitialized);
        }

        std::filesystem::remove_all(base, cleanupError);
    }


    // Domain adapters publish live facts from their owning subsystems.
    {
        DependencyGraph::SnapshotStore graph;
        Scene::SceneManager manager;
        auto& scene = manager.NewScene();
        assert(!scene.id.empty());
        scene.dirty = true;
        assert(manager.RegisterDependencyScene(scene.id));
        assert(manager.RegisterDependencyScene("adapter-scene-dependency"));
        assert(manager.AddSceneDependency(scene.id, "adapter-scene-dependency"));
        auto snapshot = SceneSubsystemAdapter::Publish(graph, manager);
        assert(snapshot);
        const auto* node = snapshot.Value()->FindNode("scene/" + scene.id);
        assert(node && node->kind == "scene" && node->properties.at("dirty") == "true");
        assert(snapshot.Value()->FindNode("scene/adapter-scene-dependency"));
        assert(snapshot.Value()->Outgoing("scene/" + scene.id).size() == 1);
        assert(manager.RemoveSceneDependency(scene.id, "adapter-scene-dependency"));
        auto refreshed = SceneSubsystemAdapter::Publish(graph, manager);
        assert(refreshed && refreshed.Value()->Outgoing("scene/" + scene.id).empty());
    }
    {
        DependencyGraph::SnapshotStore graph;
        Scene::SceneManager emptyManager;
        auto emptySnapshot = SceneSubsystemAdapter::Publish(graph, emptyManager);
        assert(emptySnapshot);
        assert(emptySnapshot.Value()->Nodes().empty());
        assert(emptySnapshot.Value()->Edges().empty());
    }
    {
        DependencyGraph::SnapshotStore graph;
        Scene::World ownerWorld;
        Scene::WorldResourceOwnership resources;
        auto texture = std::make_shared<int>(42);
        assert(resources.RegisterOwner(ownerWorld, "textures/test-albedo", texture));
        auto snapshot = ResourceSubsystemAdapter::Publish(graph, resources);
        assert(snapshot && snapshot.Value()->FindNode("memory/world-resource-ownership"));
        assert(snapshot.Value()->FindNode("memory/world-resource-ownership")->properties.at("owned_resources") == "1");
        assert(snapshot.Value()->FindNode("resource/textures/test-albedo"));
        assert(snapshot.Value()->FindNode("world/" + std::to_string(ownerWorld.GetWorldId())));
        assert(snapshot.Value()->Outgoing("memory/world-resource-ownership").size() == 1);
    }
    {
        DependencyGraph::SnapshotStore graph;
        Resources::SnapshotAssetDependencyGraph assetGraph;
        assetGraph.snapshotGeneration = 9;
        Resources::SnapshotGenericDependencyIdentity mesh{"mesh", "mesh-asset", {}};
        Resources::SnapshotGenericDependencyIdentity texture{"texture", "texture-asset", "albedo"};
        assetGraph.root = mesh;
        assetGraph.genericNodes = {mesh, texture,
            Resources::SnapshotGenericDependencyIdentity{"mesh", "shared-asset", {}},
            Resources::SnapshotGenericDependencyIdentity{"texture", "shared-asset", {}}};
        assetGraph.nodes.push_back({"shared-asset", Resources::SnapshotAssetKind::Mesh, 111, 7, {}});
        assetGraph.nodes.push_back({"shared-asset", Resources::SnapshotAssetKind::Texture, 222, 9, {}});
        assetGraph.genericEdges.push_back({mesh, texture});
        auto snapshot = ResourceSubsystemAdapter::PublishAssets(graph, assetGraph);
        assert(snapshot);
        assert(snapshot.Value()->FindNode("asset/4:mesh/10:mesh-asset/0:"));
        assert(snapshot.Value()->FindNode("asset/7:texture/13:texture-asset/6:albedo"));
        assert(snapshot.Value()->Outgoing("asset/4:mesh/10:mesh-asset/0:").size() == 1);
        const auto* sharedMesh = snapshot.Value()->FindNode("asset/4:mesh/12:shared-asset/0:");
        const auto* sharedTexture = snapshot.Value()->FindNode("asset/7:texture/12:shared-asset/0:");
        assert(sharedMesh && sharedMesh->version == "7" && sharedMesh->properties.at("estimated_cpu_bytes") == "111");
        assert(sharedTexture && sharedTexture->version == "9" && sharedTexture->properties.at("estimated_cpu_bytes") == "222");
        assetGraph.genericNodes = {mesh};
        assetGraph.genericEdges.clear();
        auto refreshed = ResourceSubsystemAdapter::PublishAssets(graph, assetGraph);
        assert(refreshed && refreshed.Value()->Outgoing("asset/4:mesh/10:mesh-asset/0:").empty());
        assert(refreshed.Value()->FindNode("asset/7:texture/13:texture-asset/6:albedo")->properties.at("ingestion.active") == "false");
    }
    {
        DependencyGraph::SnapshotStore graph;
        Renderer::D3D11RuntimeRenderer renderer;
        auto snapshot = RendererSubsystemAdapter::Publish(graph, renderer);
        assert(snapshot && snapshot.Value()->FindNode("renderer/d3d11-runtime")->properties.at("ready") == "false");
    }
    {
        DependencyGraph::SnapshotStore graph;
        DependencyGraph::Context context;
        context.project = "adapter-project"; context.platform = "windows"; context.architecture = "x64";
        context.build_configuration = "debug"; context.runtime_environment = "editor";
        context.features.insert("rendering");
        auto snapshot = PlatformSubsystemAdapter::Publish(graph, context);
        assert(snapshot && snapshot.Value()->GetContext().features.contains("rendering"));
    }
    {
        DependencyGraph::SnapshotStore graph;
        DependencyGraph::Context invalidContext;
        const auto before = graph.Current();
        auto rejected = PlatformSubsystemAdapter::Publish(graph, invalidContext);
        assert(!rejected && rejected.Failure().code == DependencyGraph::ErrorCode::InvalidArgument);
        assert(graph.Current()->Revision() == before->Revision());
    }
    {
        DependencyGraph::SnapshotStore graph;
        DependencyGraph::Context context;
        context.project = "adapter-project"; context.platform = "windows"; context.architecture = "x64";
        auto first = PlatformSubsystemAdapter::Publish(graph, context);
        assert(first && first.Value()->FindNode("platform/windows"));
        context.capabilities.insert("raytracing");
        auto updated = PlatformSubsystemAdapter::Publish(graph, context);
        assert(updated && updated.Value()->Revision() == first.Value()->Revision() + 1);
        assert(updated.Value()->FindNode("platform/windows")->properties.at("capability.raytracing") == "available");
    }
    {
        DependencyGraph::SnapshotStore graph;
        Audio::AudioEngine engine;
        auto snapshot = AudioSubsystemAdapter::Publish(graph, engine);
        assert(snapshot && snapshot.Value()->FindNode("audio/engine/" + std::to_string(engine.GetId())));
    }
    {
        DependencyGraph::SnapshotStore graph;
        Runtime::RuntimePluginInfo core; core.id = "core"; core.name = "Core"; core.versionMajor = 1;
        Runtime::RuntimePluginInfo renderer; renderer.id = "renderer"; renderer.name = "Renderer"; renderer.versionMajor = 2;
        renderer.dependencies = {"core"};
        const std::vector<Runtime::RuntimePluginInfo> inventory{renderer, core};
        auto snapshot = PluginSubsystemAdapter::PublishInventory(graph, inventory);
        assert(snapshot && snapshot.Value()->FindNode("plugin/renderer") && snapshot.Value()->FindNode("plugin/core"));
        assert(snapshot.Value()->FindEdge("plugin/renderer.requires.core"));
        DependencyGraph::SnapshotStore missingGraph;
        const auto before = missingGraph.Current();
        auto missing = PluginSubsystemAdapter::PublishInventory(missingGraph, {renderer});
        assert(!missing && missing.Failure().code == DependencyGraph::ErrorCode::NotFound);
        assert(missingGraph.Current()->Revision() == before->Revision());
        DependencyGraph::SnapshotStore duplicateGraph;
        auto duplicate = PluginSubsystemAdapter::PublishInventory(duplicateGraph, {core, core});
        assert(!duplicate && duplicate.Failure().code == DependencyGraph::ErrorCode::AlreadyExists);
        assert(duplicateGraph.Current()->Revision() == 0);
    }
    {
        DependencyGraph::SnapshotStore graph;
        Scene::SystemScheduler scheduler;
        Runtime::RuntimePluginManager plugins(scheduler);
        auto snapshot = PluginSubsystemAdapter::Publish(graph, plugins);
        assert(snapshot);
        assert(snapshot.Value()->FindNode("plugin-manager/runtime"));
        assert(snapshot.Value()->FindNode("plugin-manager/runtime")->properties.at("loaded_count") == "0");
    }

    return 0;
}
