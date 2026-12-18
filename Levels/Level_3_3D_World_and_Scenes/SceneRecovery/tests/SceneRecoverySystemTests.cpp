#include "GPlatform/Scene/SceneRecoverySystem.hpp"

#include <chrono>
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


    void SetModifiedTime(const std::filesystem::path& path, std::filesystem::file_time_type time)
    {
        std::error_code error;
        std::filesystem::last_write_time(path, time, error);
        Require(!error, "Could not set deterministic backup modification time.");
    }

    void WriteCorruptCheckpoint(const std::filesystem::path& path, const char* contents)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        Require(static_cast<bool>(file), "Could not create corrupt backup fixture.");
        file << contents;
        Require(static_cast<bool>(file), "Could not write corrupt backup fixture.");
    }

    void TestNewestCorruptBackupFallsBackAcrossMultipleRecoveryPoints()
    {
        const auto root = std::filesystem::temp_directory_path() / "GPlatform.SceneRecovery.multiple-fallback";
        const auto primary = root / "primary.gscene";
        const auto backups = root / "backups";
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        std::filesystem::create_directories(backups);
        WriteCorruptCheckpoint(primary, "corrupt primary");

        const auto oldest = backups / "01-oldest-valid.gscene";
        const auto middle = backups / "02-middle-valid.gscene";
        const auto newest = backups / "03-newest-corrupt.gscene";

        World oldestWorld;
        const auto oldestId = oldestWorld.CreateEntity("Oldest Valid Recovery", 911);
        World middleWorld;
        middleWorld.CreateEntity("Middle Valid Recovery", 912);

        SceneRecoverySystem recovery;
        Require(recovery.CreateCheckpoint(oldestWorld, "oldest", L"Oldest", oldest).success,
            "Could not create oldest valid recovery point.");
        Require(recovery.CreateCheckpoint(middleWorld, "middle", L"Middle", middle).success,
            "Could not create middle valid recovery point.");
        WriteCorruptCheckpoint(newest, "truncated newest backup");

        const auto now = std::filesystem::file_time_type::clock::now();
        SetModifiedTime(oldest, now - std::chrono::hours(3));
        SetModifiedTime(middle, now - std::chrono::hours(2));
        SetModifiedTime(newest, now - std::chrono::hours(1));

        World destination;
        destination.CreateEntity("Replace Only After Valid Candidate", 913);
        const auto result = recovery.RecoverWithFallback(destination, primary, backups);
        Require(result.success, "Recovery did not continue past the newest corrupt backup.");
        Require(result.checkpoint == middle,
            "Recovery did not select the newest valid backup after rejecting the corrupt newest point.");
        Require(destination.EntityCount() == 1 && destination.FindEntity(912) &&
            !destination.FindEntity(oldestId),
            "Recovery restored the wrong recovery point.");
        Require(result.attemptedCheckpoints.size() == 3 &&
            result.attemptedCheckpoints[0] == primary &&
            result.attemptedCheckpoints[1] == newest &&
            result.attemptedCheckpoints[2] == middle,
            "Recovery attempt history did not preserve the exact candidate order.");
        std::filesystem::remove_all(root, ignored);
    }

    void TestAllCorruptBackupsPreserveDestinationAndReportEveryAttempt()
    {
        const auto root = std::filesystem::temp_directory_path() / "GPlatform.SceneRecovery.all-corrupt";
        const auto primary = root / "primary.gscene";
        const auto backups = root / "backups";
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        std::filesystem::create_directories(backups);
        WriteCorruptCheckpoint(primary, "corrupt primary");
        const auto first = backups / "first.gscene";
        const auto second = backups / "second.gscene";
        WriteCorruptCheckpoint(first, "corrupt first backup");
        WriteCorruptCheckpoint(second, "corrupt second backup");
        const auto now = std::filesystem::file_time_type::clock::now();
        SetModifiedTime(first, now - std::chrono::hours(2));
        SetModifiedTime(second, now - std::chrono::hours(1));

        World destination;
        const auto keep = destination.CreateEntity("Must Survive Every Failed Candidate", 921);
        SceneRecoverySystem recovery;
        const auto result = recovery.RecoverWithFallback(destination, primary, backups);
        Require(!result.success, "Recovery accepted a set containing only corrupt candidates.");
        Require(destination.EntityCount() == 1 && destination.FindEntity(keep),
            "Failed recovery mutated the live destination.");
        Require(result.attemptedCheckpoints.size() == 3 &&
            result.attemptedCheckpoints[0] == primary &&
            result.attemptedCheckpoints[1] == second &&
            result.attemptedCheckpoints[2] == first,
            "Failed recovery did not report every attempted corrupt candidate in order.");
        std::filesystem::remove_all(root, ignored);
    }

    void TestEqualTimestampBackupsUseDeterministicPathOrder()
    {
        const auto root = std::filesystem::temp_directory_path() / "GPlatform.SceneRecovery.equal-time";
        const auto primary = root / "primary.gscene";
        const auto backups = root / "backups";
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
        std::filesystem::create_directories(backups);
        WriteCorruptCheckpoint(primary, "corrupt primary");

        const auto alpha = backups / "alpha.gscene";
        const auto beta = backups / "beta.gscene";
        World alphaWorld;
        alphaWorld.CreateEntity("Alpha Recovery", 931);
        World betaWorld;
        betaWorld.CreateEntity("Beta Recovery", 932);
        SceneRecoverySystem recovery;
        Require(recovery.CreateCheckpoint(alphaWorld, "alpha", L"Alpha", alpha).success,
            "Could not create alpha recovery point.");
        Require(recovery.CreateCheckpoint(betaWorld, "beta", L"Beta", beta).success,
            "Could not create beta recovery point.");
        const auto sameTime = std::filesystem::file_time_type::clock::now() - std::chrono::hours(1);
        SetModifiedTime(alpha, sameTime);
        SetModifiedTime(beta, sameTime);

        World destination;
        const auto result = recovery.RecoverWithFallback(destination, primary, backups);
        Require(result.success && result.checkpoint == alpha,
            "Equal-timestamp backups did not use deterministic lexical path order.");
        Require(result.attemptedCheckpoints.size() == 2 &&
            result.attemptedCheckpoints[0] == primary &&
            result.attemptedCheckpoints[1] == alpha,
            "Deterministic tie-break attempt order was not reported.");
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
        TestNewestCorruptBackupFallsBackAcrossMultipleRecoveryPoints();
        std::cout << "PASS newest corrupt backup falls back to newest valid recovery point\n";
        TestAllCorruptBackupsPreserveDestinationAndReportEveryAttempt();
        std::cout << "PASS all corrupt backups preserve destination and report attempts\n";
        TestEqualTimestampBackupsUseDeterministicPathOrder();
        std::cout << "PASS deterministic ordering for equal backup timestamps\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL scene recovery: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
