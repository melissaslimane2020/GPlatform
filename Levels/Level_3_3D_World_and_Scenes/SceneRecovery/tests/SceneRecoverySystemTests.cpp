#include "GPlatform/Scene/SceneRecoverySystem.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
    using namespace GPlatform::Scene;
    void Require(bool value, const char* message)
    {
        if (!value) throw std::runtime_error(message);
    }

    void TestDetectsInvalidEntityAndTransform()
    {
        World world;
        const auto id = world.CreateEntity("");
        TransformComponent transform;
        transform.position[1] = std::numeric_limits<float>::quiet_NaN();
        transform.scale[0] = 0.0f;
        world.AddComponent<TransformComponent>(id, transform);

        SceneRecoverySystem recovery;
        const auto report = recovery.Validate(world);
        Require(!report.IsValid() && report.ErrorCount() >= 3,
            "World validation did not detect invalid entity metadata and transform values.");
    }

    void TestCheckpointAndRecoveryAreTransactional()
    {
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.SceneRecovery.checkpoint.gscene";
        std::error_code ignored;
        std::filesystem::remove(path, ignored);

        World source;
        const auto root = source.CreateEntity("Recovery Root", 71);
        const auto child = source.CreateEntity("Recovery Child", 72);
        TransformComponent transform;
        transform.position[0] = 19.0f;
        source.AddComponent<TransformComponent>(child, transform);
        Require(source.SetParent(child, root), "Could not build checkpoint hierarchy.");

        SceneRecoverySystem recovery;
        const auto checkpoint = recovery.CreateCheckpoint(source, "recovery-world", L"Recovery World", path);
        Require(checkpoint.success, "Could not create a valid world checkpoint.");
        Require(recovery.ValidateCheckpoint(path).success, "A valid checkpoint did not pass validation.");

        World destination;
        const auto keep = destination.CreateEntity("Keep Until Commit");
        const auto restored = recovery.Recover(destination, path);
        Require(restored.success, "Recovery from a valid checkpoint failed.");
        Require(destination.EntityCount() == 2 && destination.FindEntity(71) &&
            destination.FindEntity(72) && destination.GetParent(72) == 71,
            "Recovery did not restore entities and hierarchy.");
        Require(destination.GetComponent<TransformComponent>(72)->position[0] == 19.0f,
            "Recovery did not restore component data.");
        Require(!destination.FindEntity(keep), "Successful recovery did not atomically replace destination.");
        std::filesystem::remove(path, ignored);
    }

    void TestCorruptCheckpointNeverMutatesDestination()
    {
        const auto path = std::filesystem::temp_directory_path() / "GPlatform.SceneRecovery.corrupt.gscene";
        {
            std::ofstream file(path, std::ios::binary | std::ios::trunc);
            file << "corrupt snapshot";
        }
        World destination;
        const auto keep = destination.CreateEntity("Preserve Me");
        SceneRecoverySystem recovery;
        const auto result = recovery.Recover(destination, path);
        Require(!result.success, "Corrupt checkpoint was accepted.");
        Require(destination.EntityCount() == 1 && destination.FindEntity(keep),
            "Failed recovery changed the live world.");
        std::error_code ignored;
        std::filesystem::remove(path, ignored);
    }
    void TestCorruptPrimaryFallsBackToNewestValidBackup()
    {
        const auto root = std::filesystem::temp_directory_path() / "GPlatform.SceneRecovery.fallback";
        const auto primary = root / "primary.gscene";
        const auto backups = root / "backups";
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        std::filesystem::create_directories(root);

        {
            std::ofstream file(primary, std::ios::binary | std::ios::trunc);
            file << "corrupt primary scene";
        }

        World source;
        const auto expected = source.CreateEntity("Recovered From Backup", 901);
        SceneRecoverySystem recovery;
        const auto saved = recovery.CreateRecoveryPoint(source, "fallback-scene", L"Fallback Scene", backups);
        Require(saved.success && std::filesystem::exists(saved.checkpoint),
            "Could not create an on-disk recovery point.");

        World destination;
        destination.CreateEntity("Preserve Until Backup Commit", 902);
        const auto restored = recovery.RecoverWithFallback(destination, primary, backups);
        Require(restored.success, "A corrupt primary did not fall back to a valid backup.");
        Require(destination.EntityCount() == 1 && destination.FindEntity(expected),
            "Backup fallback did not restore the expected scene.");
        Require(restored.checkpoint == saved.checkpoint,
            "Fallback did not report the backup that was actually restored.");
        Require(restored.attemptedCheckpoints.size() == 2,
            "Fallback did not report both the primary and backup attempts.");
        std::filesystem::remove_all(root, ignored);
    }

}

int main()
{
    try
    {
        TestDetectsInvalidEntityAndTransform();
        std::cout << "PASS scene integrity validation\n";
        TestCheckpointAndRecoveryAreTransactional();
        std::cout << "PASS checkpoint and transactional recovery\n";
        TestCorruptCheckpointNeverMutatesDestination();
        std::cout << "PASS corrupt checkpoint rollback\n";
        TestCorruptPrimaryFallsBackToNewestValidBackup();
        std::cout << "PASS automatic backup fallback\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL scene recovery: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
