#include "GPlatform/Editor/EditTransaction.hpp"

#include <atomic>
#include <cassert>
#include <thread>

using namespace GPlatform::Editor;

namespace
{
    EditTargetContext Target(std::string source, std::string object = "object-A",
        std::string property = "transform.position.x", std::string panel = "Inspector")
    {
        EditTargetContext target;
        target.sourceKind = "SceneEntity";
        target.sourceId = std::move(source);
        target.objectId = std::move(object);
        target.componentId = "Transform";
        target.propertyId = std::move(property);
        target.editorContextId = std::move(panel);
        target.objectGeneration = 3;
        target.worldId = 9;
        return target;
    }
}

int main()
{
    EditTransactionManager manager;
    auto objectA = manager.Begin(Target("scene-1", "entity-11"));
    auto objectB = manager.Begin(Target("scene-1", "entity-12"));
    assert(objectA.transactionId != 0 && objectB.transactionId != 0);
    assert(manager.Apply(objectA, [] { return true; }));
    assert(manager.Apply(objectB, [] { return true; }));

    auto inspector = manager.Begin(Target("scene-1", "entity-11"));
    auto sceneView = manager.Begin(Target("scene-1", "entity-11", "transform.position.x", "SceneView"));
    assert(inspector.baseRevision == sceneView.baseRevision);
    assert(manager.Apply(inspector, [] { return true; }));
    assert(manager.Apply(sceneView, [] { return true; }).status == EditTransactionStatus::Conflict);

    auto asset = manager.Begin(Target("asset-library", "asset-44", "material.roughness", "MaterialEditor"));
    assert(manager.Apply(asset, [] { return true; }));
    auto otherProperty = manager.Begin(Target("asset-library", "asset-44", "material.metallic", "MaterialEditor"));
    assert(manager.Apply(otherProperty, [] { return true; }));

    auto cancelled = manager.Begin(Target("scene-1", "entity-99"));
    assert(manager.Cancel(cancelled) == EditTransactionStatus::Cancelled);
    assert(manager.Apply(cancelled, [] { return true; }).status == EditTransactionStatus::Invalid);

    auto concurrentA = manager.Begin(Target("scene-2", "entity-77", "enabled"));
    auto concurrentB = manager.Begin(Target("scene-2", "entity-77", "enabled", "Hierarchy"));
    std::atomic<int> applied{0};
    std::thread first([&] { if (manager.Apply(concurrentA, [] { return true; })) ++applied; });
    std::thread second([&] { if (manager.Apply(concurrentB, [] { return true; })) ++applied; });
    first.join();
    second.join();
    assert(applied.load() == 1);
    assert(manager.GetRevision(concurrentA) == 1);
    return 0;
}
