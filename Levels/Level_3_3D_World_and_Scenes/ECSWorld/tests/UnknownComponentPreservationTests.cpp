#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"
#include <cstdlib>
#include <filesystem>
#include <string>

using namespace GPlatform::Scene;

int main()
{
    const auto path = std::filesystem::temp_directory_path() / "GPlatformUnknownComponentPreservation.scene";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    Scene source;
    source.id = "unknown-component-roundtrip";
    const EntityId entity = source.world.CreateEntity("Forward compatible entity");
    source.world.AddComponent<TransformComponent>(entity);

    const std::string unknownA = "FUTURE_PHYSICS 1 9001 \"solver=XPBD;iterations=48;stiffness=0.875\"";
    const std::string unknownB = "PLUGIN_COMPONENT 1 \"vendor.example.weather\" 3 17 29 41";
    source.unknownComponentRecords = {unknownA, unknownB};

    if (!SceneSerializer::Save(source, path)) return EXIT_FAILURE;

    Scene loaded;
    if (!SceneSerializer::Load(loaded, path)) return EXIT_FAILURE;
    if (loaded.unknownComponentRecords != source.unknownComponentRecords) return EXIT_FAILURE;
    if (!loaded.world.FindEntity(entity) || !loaded.world.GetComponent<TransformComponent>(entity))
        return EXIT_FAILURE;

    // Saving again must retain the exact opaque records through a second load cycle.
    if (!SceneSerializer::Save(loaded, path)) return EXIT_FAILURE;
    Scene reloaded;
    if (!SceneSerializer::Load(reloaded, path)) return EXIT_FAILURE;
    if (reloaded.unknownComponentRecords != source.unknownComponentRecords) return EXIT_FAILURE;

    // A malformed opaque record must not be allowed to inject extra archive records.
    reloaded.unknownComponentRecords.push_back("BROKEN_COMPONENT\nENTITY 999 1 \"Injected\"");
    if (SceneSerializer::Save(reloaded, path)) return EXIT_FAILURE;

    std::filesystem::remove(path, ignored);
    return EXIT_SUCCESS;
}
