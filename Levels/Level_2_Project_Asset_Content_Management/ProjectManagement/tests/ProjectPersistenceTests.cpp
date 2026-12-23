#include "GPlatform/Project/ProjectManager.hpp"
#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/ProjectExportService.hpp"
#include "GPlatform/Project/DependencyExtractorRegistry.hpp"
#include "GPlatform/Project/ProjectManifest.hpp"
#include "GPlatform/Project/ProjectDocument.hpp"
#include "GPlatform/Project/ProjectRecoveryService.hpp"
#include "GPlatform/Project/ProjectFileTransactionStore.hpp"
#include "GPlatform/Timeline/TimelineSerializer.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "GPlatform/Scene/SceneManager.hpp"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <algorithm>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
    void Require(bool condition, const char* message)
    {
        if (!condition) throw std::runtime_error(message);
    }
}

int main()
{
    using namespace GPlatform::Project;
    const auto root = std::filesystem::temp_directory_path() / L"gplatform-project-persistence-tests";
    std::error_code error;

    std::filesystem::remove_all(root, error);
    Require(!error, "Could not clear stale project persistence test data.");
    std::filesystem::create_directories(root, error);
    Require(!error, "Could not create test directory.");

    const auto manifestPath = root / L"Project.gproj";
    ProjectManager manager;
    Require(manager.Create(manifestPath, L"مشروع مونتاج"), "Project creation failed.");
    Require(manager.IsOpen(), "Created project was not activated.");

    const auto* initial = manager.GetManifest();
    Require(initial != nullptr && initial->name == L"مشروع مونتاج", "Unicode project name was not retained.");
    const auto originalTimeline = initial->startTimeline;

    Require(manager.SetStartTimeline(std::filesystem::path(L"Timelines/Cut.gtimeline")),
        "Valid project-relative Timeline path was rejected.");
    Require(manager.Save(), "Updated project manifest could not be saved.");

    const auto backupPath = std::filesystem::path(manifestPath.wstring() + L".bak");
    Require(std::filesystem::is_regular_file(backupPath), "Previous manifest backup was not created.");

    ProjectManifest backup;
    Require(ProjectManifest::Load(backupPath, backup), "Previous manifest backup is not readable.");
    Require(backup.name == L"مشروع مونتاج" && backup.startTimeline == originalTimeline,
        "Backup does not contain the previous committed manifest state.");

    const auto activePath = manager.GetManifestPath();
    const auto invalidPath = root / L"Invalid.gproj";
    {
        std::ofstream invalid(invalidPath, std::ios::binary | std::ios::trunc);
        invalid << "not a GPlatform project";
        Require(static_cast<bool>(invalid), "Could not write invalid-project fixture.");
    }
    Require(!manager.Open(invalidPath), "Invalid project was unexpectedly accepted.");
    Require(manager.IsOpen() && manager.GetManifestPath() == activePath,
        "Failed project open replaced the active project.");

    // Create must refuse to merge into a non-empty destination and preserve
    // both the existing user data and the currently active project session.
    const auto occupiedRoot = root / L"OccupiedProject";
    std::filesystem::create_directories(occupiedRoot, error);
    Require(!error, "Could not create occupied-project fixture directory.");
    const auto occupiedMarker = occupiedRoot / L"keep.txt";
    {
        std::ofstream marker(occupiedMarker, std::ios::binary | std::ios::trunc);
        marker << "preserve existing user data";
        Require(static_cast<bool>(marker), "Could not create occupied-project marker.");
    }
    const auto activeBeforeRejectedCreate = manager.GetManifestPath();
    Require(!manager.Create(occupiedRoot / L"Occupied.gproj", L"Must not overwrite"),
        "Project creation unexpectedly merged into a non-empty destination.");
    Require(std::filesystem::is_regular_file(occupiedMarker) &&
        manager.IsOpen() && manager.GetManifestPath() == activeBeforeRejectedCreate,
        "Rejected project creation damaged existing data or changed the active session.");

    // Strict manifest parsing rejects duplicate and unknown keys without
    // mutating the output object.
    const auto malformedManifestPath = root / L"Malformed.gproj";
    {
        std::ofstream malformed(malformedManifestPath, std::ios::binary | std::ios::trunc);
        malformed << "GPLATFORM_PROJECT 2\n"
            << "id " << std::quoted(manager.GetManifest()->id) << "\n"
            << "name " << std::quoted(std::string("Malformed")) << "\n"
            << "name " << std::quoted(std::string("Duplicate")) << "\n"
            << "start_scene " << std::quoted(std::string("Scenes/Main.gscene")) << "\n"
            << "asset_directory " << std::quoted(std::string("Assets")) << "\n"
            << "start_timeline " << std::quoted(std::string("Timelines/Cut.gtimeline")) << "\n";
        Require(static_cast<bool>(malformed), "Could not write duplicate-key manifest fixture.");
    }
    ProjectManifest unchangedManifest;
    unchangedManifest.id = "unchanged";
    Require(!ProjectManifest::Load(malformedManifestPath, unchangedManifest) &&
        unchangedManifest.id == "unchanged",
        "Manifest loader accepted duplicate keys or modified output on failure.");

    const auto legacyV1ManifestPath = root / L"LegacyV1.gproj";
    {
        std::ofstream legacy(legacyV1ManifestPath, std::ios::binary | std::ios::trunc);
        legacy << "GPLATFORM_PROJECT 1\n"
            << "id " << std::quoted(manager.GetManifest()->id) << '\n'
            << "name " << std::quoted(std::string("Legacy v1")) << '\n'
            << "asset_directory " << std::quoted(std::string("Assets")) << '\n'
            << "start_timeline " << std::quoted(std::string("Timelines/Main.gtimeline")) << '\n';
        Require(static_cast<bool>(legacy), "Could not write legacy v1 manifest fixture.");
    }
    ProjectManifest migratedV1Manifest;
    Require(ProjectManifest::Load(legacyV1ManifestPath, migratedV1Manifest) &&
        migratedV1Manifest.version == ProjectManifest::CurrentVersion &&
        migratedV1Manifest.startScene == L"Scenes/Main.gscene",
        "Manifest v1 compatibility did not apply the documented startup Scene default.");

    // ProjectDocument::Load must persist the compatibility migration, not merely
    // synthesize v2 defaults in memory. The v1 source remains recoverable as .bak.
    ProjectManager migratedDocumentProject;
    GPlatform::Timeline::TimelineEngine migratedDocumentTimeline;
    AssetRegistry migratedDocumentAssets;
    std::filesystem::path migratedDocumentTimelinePath;
    Require(ProjectDocument::Load(migratedDocumentProject, migratedDocumentTimeline,
        migratedDocumentAssets, legacyV1ManifestPath, migratedDocumentTimelinePath),
        "ProjectDocument could not load and migrate a legacy v1 project.");
    Require(migratedDocumentProject.GetManifest() != nullptr &&
        migratedDocumentProject.GetManifest()->version == ProjectManifest::CurrentVersion &&
        migratedDocumentProject.GetManifest()->startScene == L"Scenes/Main.gscene",
        "ProjectDocument did not publish the normalized legacy manifest.");
    {
        std::ifstream migratedManifest(legacyV1ManifestPath, std::ios::binary);
        std::string migratedHeader;
        std::getline(migratedManifest, migratedHeader);
        Require(migratedHeader == "GPLATFORM_PROJECT 2",
            "Legacy ProjectDocument load did not durably rewrite the manifest as v2.");
        std::ifstream legacyBackup(legacyV1ManifestPath.wstring() + L".bak", std::ios::binary);
        std::string backupHeader;
        std::getline(legacyBackup, backupHeader);
        Require(backupHeader == "GPLATFORM_PROJECT 1",
            "Manifest migration did not preserve the original v1 document as its backup.");
    }

    const auto unknownManifestPath = root / L"UnknownField.gproj";
    {
        std::ofstream unknown(unknownManifestPath, std::ios::binary | std::ios::trunc);
        unknown << "GPLATFORM_PROJECT 2\n"
            << "id " << std::quoted(manager.GetManifest()->id) << "\n"
            << "name " << std::quoted(std::string("Unknown field")) << "\n"
            << "start_scene " << std::quoted(std::string("Scenes/Main.gscene")) << "\n"
            << "asset_directory " << std::quoted(std::string("Assets")) << "\n"
            << "start_timeline " << std::quoted(std::string("Timelines/Cut.gtimeline")) << "\n"
            << "unrecognized " << std::quoted(std::string("must reject")) << "\n";
        Require(static_cast<bool>(unknown), "Could not write unknown-field manifest fixture.");
    }
    Require(!ProjectManifest::Load(unknownManifestPath, unchangedManifest),
        "Manifest loader accepted an unknown schema field.");

    const auto missingStartupManifestPath = root / L"MissingStartup.gproj";
    auto missingStartupManifest = *manager.GetManifest();
    missingStartupManifest.startScene = L"Scenes/DoesNotExist.gscene";
    Require(missingStartupManifest.Save(missingStartupManifestPath),
        "Could not write missing-startup Scene manifest fixture.");
    const auto activeBeforeMissingStartupOpen = manager.GetManifestPath();
    Require(!manager.Open(missingStartupManifestPath) &&
        manager.GetManifestPath() == activeBeforeMissingStartupOpen,
        "Open accepted a missing startup Scene or replaced the active project.");

    const auto missingTimelineManifestPath = root / L"MissingStartupTimeline.gproj";
    auto missingTimelineManifest = *manager.GetManifest();
    missingTimelineManifest.startTimeline = L"Timelines/DoesNotExist.gtimeline";
    Require(missingTimelineManifest.Save(missingTimelineManifestPath),
        "Could not write missing-startup Timeline manifest fixture.");
    Require(!manager.Open(missingTimelineManifestPath) &&
        manager.GetManifestPath() == activeBeforeMissingStartupOpen,
        "Open accepted a missing startup Timeline or replaced the active project.");

    // The manager now validates startup Timeline existence and parsing at Open.
    // Materialize the selected startup Timeline before reopening this manifest.
    GPlatform::Timeline::TimelineEngine selectedStartupTimeline;
    const auto selectedStartupPath = root / L"Timelines" / L"Cut.gtimeline";
    Require(GPlatform::Timeline::TimelineSerializer::Save(selectedStartupTimeline, selectedStartupPath),
        "Could not create selected startup Timeline fixture.");

    ProjectManager reopened;
    Require(reopened.Open(manifestPath), "Saved project could not be reopened.");
    const auto* restored = reopened.GetManifest();
    Require(restored != nullptr && restored->name == L"مشروع مونتاج",
        "Project identity was not restored.");
    Require(restored->startTimeline == L"Timelines/Cut.gtimeline",
        "Active Timeline reference was not restored.");

    // Exercise the coordinated document boundary: manifest, Timeline and asset index.
    const auto timelinePath = root / L"Timelines" / L"Main.gtimeline";
    std::filesystem::create_directories(timelinePath.parent_path(), error);
    Require(!error, "Could not create Timeline directory.");
    GPlatform::Timeline::TimelineEngine timeline;
    Require(timeline.SetName("Persisted timeline"), "Could not name Timeline.");
    Require(timeline.SetDuration(12 * GPlatform::Timeline::TicksPerSecond),
        "Could not set Timeline duration.");
    Require(timeline.AddTrack(GPlatform::Timeline::TrackType::Video, "Picture").has_value(),
        "Could not add Timeline track.");
    AssetRegistry assets;
    const auto assetPath = root / L"Assets" / L"source.obj";
    const auto materialPath = root / L"Assets" / L"soldier.mtl";
    const auto texturePath = root / L"Assets" / L"textures" / L"albedo.bin";
    std::filesystem::create_directories(texturePath.parent_path(), error);
    Require(!error, "Could not create nested dependency directory.");
    {
        std::ofstream asset(assetPath, std::ios::binary | std::ios::trunc);
        asset << "mtllib soldier.mtl\no Soldier\n";
        Require(static_cast<bool>(asset), "Could not create OBJ dependency fixture.");
        std::ofstream material(materialPath, std::ios::binary | std::ios::trunc);
        material << "newmtl Soldier\nmap_Kd textures/albedo.bin\n";
        Require(static_cast<bool>(material), "Could not create MTL dependency fixture.");
        std::ofstream texture(texturePath, std::ios::binary | std::ios::trunc);
        texture << "texture payload";
        Require(static_cast<bool>(texture), "Could not create nested texture fixture.");
    }
    Require(ProjectDocument::Save(manager, timeline, assets, timelinePath),
        "Coordinated ProjectDocument save failed.");
    Require(assets.GetAssets().size() == 3,
        "ProjectDocument did not index all nested dependency fixtures.");
    const auto* rootAsset = assets.FindByPath(std::filesystem::path(L"Assets/source.obj"));
    Require(rootAsset != nullptr, "Root model asset was not indexed.");
    const auto stableAssetId = rootAsset->id;
    const auto stableAssetSha = rootAsset->metadata.sha256;
    DependencyExtractorRegistry extractorRegistry;
    std::vector<AssetDependencyReference> extractedReferences;
    std::string extractionError;
    Require(extractorRegistry.Extract(AssetType::Model, root, assetPath, extractedReferences, extractionError) &&
        extractedReferences.size() == 1 &&
        extractedReferences.front().relativePath == std::filesystem::path(L"Assets/soldier.mtl"),
        "OBJ dependency extractor did not resolve its material library.");
    Require(extractorRegistry.Extract(AssetType::Material, root, materialPath, extractedReferences, extractionError) &&
        extractedReferences.size() == 1 &&
        extractedReferences.front().relativePath == std::filesystem::path(L"Assets/textures/albedo.bin"),
        "MTL dependency extractor did not resolve its texture reference.");
    const auto traversalModel = root / L"Assets" / L"traversal.obj";
    {
        std::ofstream traversal(traversalModel, std::ios::binary | std::ios::trunc);
        traversal << "mtllib ../../outside.mtl\n";
        Require(static_cast<bool>(traversal), "Could not create traversal fixture.");
    }
    Require(!extractorRegistry.Extract(AssetType::Model, root, traversalModel,
        extractedReferences, extractionError) &&
        extractionError.find("escapes the project root") != std::string::npos,
        "Dependency extractor accepted a path escaping the project root.");
    std::filesystem::remove(traversalModel, error);
    Require(!error, "Could not remove traversal fixture.");
    GPlatform::Scene::Scene dependencyScene;
    Require(GPlatform::Scene::SceneSerializer::Load(dependencyScene, root / L"Scenes" / L"Main.gscene"),
        "Could not load startup scene for dependency graph fixture.");
    const auto modelEntity = dependencyScene.world.CreateEntity("Dependency root model");
    dependencyScene.world.AddComponent<GPlatform::Scene::ModelComponent>(modelEntity,
        GPlatform::Scene::ModelComponent{stableAssetId});
    Require(GPlatform::Scene::SceneSerializer::Save(dependencyScene, root / L"Scenes" / L"Main.gscene"),
        "Could not persist scene dependency root.");
    Require(timeline.SetName("Second committed timeline"),
        "Could not create a second committed Timeline revision.");
    Require(ProjectDocument::Save(manager, timeline, assets, timelinePath),
        "Second coordinated ProjectDocument save failed.");

    // Simulate a crash after COMMITTED was flushed but before the journal
    // directory was promoted from current to last.
    const auto transactionDirectory = root / L".gplatform" / L"transactions";
    std::filesystem::rename(transactionDirectory / L"last",
        transactionDirectory / L"current", error);
    Require(!error, "Could not stage the committed-but-unpromoted crash fixture.");

    // Simulate a crash during deletion of the previous last directory. The partial
    // directory must be retired without hiding the complete COMMITTED current journal.
    std::filesystem::create_directories(transactionDirectory / L"last", error);
    Require(!error, "Could not create interrupted old-journal cleanup fixture.");
    {
        std::ofstream partialOldJournal(transactionDirectory / L"last" / L"partial.tmp",
            std::ios::binary | std::ios::trunc);
        partialOldJournal << "partially deleted previous journal";
        Require(static_cast<bool>(partialOldJournal),
            "Could not write interrupted old-journal cleanup fixture.");
    }

    // Simulate a fresh application session: load the committed transaction, then
    // undo it using only the durable journal and persisted project files.
    ProjectManager restartedProject;
    GPlatform::Timeline::TimelineEngine restartedTimeline;
    AssetRegistry restartedAssets;
    std::filesystem::path restartedTimelinePath;
    Require(ProjectDocument::Load(restartedProject, restartedTimeline, restartedAssets,
        manifestPath, restartedTimelinePath),
        "ProjectDocument could not reopen the committed transaction after restart.");
    Require(restartedTimeline.Snapshot().name == "Second committed timeline",
        "Restart did not load the committed Timeline generation.");
    {
        std::ifstream journal(root / L".gplatform" / L"transactions" / L"last" / L"journal.txt",
            std::ios::binary);
        const std::string journalText((std::istreambuf_iterator<char>(journal)),
            std::istreambuf_iterator<char>());
        Require(journalText.find("id ") != std::string::npos &&
            journalText.find("registry ") != std::string::npos &&
            journalText.find("generation ") != std::string::npos,
            "Committed transaction journal omitted its identity or Registry provenance.");
    }
    Require(ProjectDocument::UndoLastSave(restartedProject, restartedTimeline, restartedAssets),
        "Durable UndoLastSave failed after reopening the project.");
    Require(restartedTimeline.Snapshot().name == "Persisted timeline",
        "UndoLastSave did not restore the previous Timeline after restart.");

    // A PREPARED journal represents a process interruption before commit. Recovery
    // must restore every pre-image and remove the pending transaction.
    const auto recoveryProbe = root / L"transaction-recovery-probe.bin";
    {
        std::ofstream probe(recoveryProbe, std::ios::binary | std::ios::trunc);
        probe << "committed-before-image";
        Require(static_cast<bool>(probe), "Could not create transaction recovery probe.");
    }
    Require(ProjectFileTransactionStore::Begin(root, {L"transaction-recovery-probe.bin"}),
        "Could not begin the prepared transaction recovery probe.");
    {
        std::ofstream probe(recoveryProbe, std::ios::binary | std::ios::trunc);
        probe << "uncommitted-interrupted-write";
        Require(static_cast<bool>(probe), "Could not simulate an interrupted file write.");
    }
    Require(ProjectFileTransactionStore::HasPending(root),
        "Prepared transaction journal was not persisted.");

    // Crash after creating only part of the after-image backup: PREPARED remains
    // authoritative, so recovery must roll back rather than publish a partial commit.
    std::filesystem::create_directories(root / L".gplatform" / L"transactions" /
        L"current" / L"after", error);
    Require(!error, "Could not create interrupted after-image directory.");
    {
        std::ofstream partialAfter(root / L".gplatform" / L"transactions" /
            L"current" / L"after" / L"0.bin", std::ios::binary | std::ios::trunc);
        partialAfter << "partial after-image";
        Require(static_cast<bool>(partialAfter), "Could not create interrupted after-image fixture.");
    }
    // Crash between flushing a replacement journal and atomically publishing it:
    // the durable PREPARED journal remains authoritative and the torn temp is ignored.
    {
        std::ofstream tornJournal(root / L".gplatform" / L"transactions" /
            L"current" / L"journal.tmp", std::ios::binary | std::ios::trunc);
        tornJournal << "GPLATFORM_PROJECT_TXN incomplete";
        Require(static_cast<bool>(tornJournal), "Could not create interrupted journal-write fixture.");
    }
    // Crash while staging a restore leaves a partial sibling; recovery must discard
    // that stage and reconstruct the target from the verified before-image.
    {
        std::ofstream tornRestore(recoveryProbe.wstring() + L".gptxn.restore",
            std::ios::binary | std::ios::trunc);
        tornRestore << "partial restore";
        Require(static_cast<bool>(tornRestore), "Could not create interrupted restore-stage fixture.");
    }
    Require(ProjectFileTransactionStore::Recover(root),
        "Prepared transaction recovery failed after interrupted backup/journal/restore writes.");
    {
        std::ifstream probe(recoveryProbe, std::ios::binary);
        std::string restoredBytes((std::istreambuf_iterator<char>(probe)),
            std::istreambuf_iterator<char>());
        Require(restoredBytes == "committed-before-image",
            "Prepared transaction recovery did not restore the original file bytes.");
    }
    Require(!ProjectFileTransactionStore::HasPending(root),
        "Recovery left a stale prepared transaction journal.");

    // Undo is conditional on the exact committed post-image, not just the presence
    // of a backup. An external edit must block the restore until content is reconciled.
    const auto guardedUndoPath = root / L"transaction-undo-guard.bin";
    {
        std::ofstream probe(guardedUndoPath, std::ios::binary | std::ios::trunc);
        probe << "before-guard";
    }
    Require(ProjectFileTransactionStore::Begin(root, {L"transaction-undo-guard.bin"}),
        "Could not begin guarded Undo transaction.");
    {
        std::ofstream probe(guardedUndoPath, std::ios::binary | std::ios::trunc);
        probe << "committed-after";
    }
    Require(ProjectFileTransactionStore::Commit(root),
        "Could not commit guarded Undo transaction.");
    {
        std::ofstream probe(guardedUndoPath, std::ios::binary | std::ios::trunc);
        probe << "external-change";
    }
    Require(!ProjectFileTransactionStore::UndoLast(root),
        "Undo overwrote an external edit made after the committed transaction.");
    {
        std::ofstream probe(guardedUndoPath, std::ios::binary | std::ios::trunc);
        probe << "committed-after";
    }
    Require(ProjectFileTransactionStore::UndoLast(root),
        "Undo refused after the committed post-image was restored.");
    {
        std::ifstream probe(guardedUndoPath, std::ios::binary);
        std::string restoredBytes((std::istreambuf_iterator<char>(probe)),
            std::istreambuf_iterator<char>());
        Require(restoredBytes == "before-guard",
            "Guarded Undo did not restore the exact pre-transaction bytes.");
    }

    // A process can stop after publishing UNDOING and after restoring only a
    // subset of files. Recovery must be idempotent and finish every before-image.
    const auto undoCrashRoot = root / L"UndoCrashRecovery";
    std::filesystem::create_directories(undoCrashRoot, error);
    Require(!error, "Could not create interrupted Undo project.");
    const auto undoCrashA = undoCrashRoot / L"a.bin";
    const auto undoCrashB = undoCrashRoot / L"nested" / L"b.bin";
    std::filesystem::create_directories(undoCrashB.parent_path(), error);
    Require(!error, "Could not create interrupted Undo nested directory.");
    {
        std::ofstream a(undoCrashA, std::ios::binary | std::ios::trunc);
        std::ofstream b(undoCrashB, std::ios::binary | std::ios::trunc);
        a << "before-a";
        b << "before-b";
        Require(static_cast<bool>(a) && static_cast<bool>(b),
            "Could not create interrupted Undo before-images.");
    }
    Require(ProjectFileTransactionStore::Begin(undoCrashRoot, {L"a.bin", L"nested/b.bin"}),
        "Could not begin interrupted Undo transaction.");
    {
        std::ofstream a(undoCrashA, std::ios::binary | std::ios::trunc);
        std::ofstream b(undoCrashB, std::ios::binary | std::ios::trunc);
        a << "after-a";
        b << "after-b";
        Require(static_cast<bool>(a) && static_cast<bool>(b),
            "Could not write interrupted Undo after-images.");
    }
    Require(ProjectFileTransactionStore::Commit(undoCrashRoot),
        "Could not commit interrupted Undo transaction.");
    const auto undoJournalPath = undoCrashRoot / L".gplatform" / L"transactions" /
        L"last" / L"journal.txt";
    {
        std::ifstream journalInput(undoJournalPath, std::ios::binary);
        std::string journalText((std::istreambuf_iterator<char>(journalInput)),
            std::istreambuf_iterator<char>());
        const auto committedState = journalText.find("state 1\n");
        Require(committedState != std::string::npos,
            "Committed Undo fixture did not contain the COMMITTED state.");
        journalText.replace(committedState, 7, "state 3");
        std::ofstream journalOutput(undoJournalPath, std::ios::binary | std::ios::trunc);
        journalOutput << journalText;
        Require(static_cast<bool>(journalOutput),
            "Could not stage durable UNDOING state for crash recovery.");
    }
    {
        std::ofstream restoredA(undoCrashA, std::ios::binary | std::ios::trunc);
        restoredA << "before-a";
        std::ofstream partialStage(undoCrashB.wstring() + L".gptxn.restore",
            std::ios::binary | std::ios::trunc);
        partialStage << "partial restore";
        Require(static_cast<bool>(restoredA) && static_cast<bool>(partialStage),
            "Could not simulate a crash midway through multi-file Undo.");
    }
    Require(ProjectFileTransactionStore::Recover(undoCrashRoot),
        "Recovery could not finish an interrupted multi-file Undo.");
    {
        std::ifstream a(undoCrashA, std::ios::binary);
        std::ifstream b(undoCrashB, std::ios::binary);
        const std::string bytesA((std::istreambuf_iterator<char>(a)), std::istreambuf_iterator<char>());
        const std::string bytesB((std::istreambuf_iterator<char>(b)), std::istreambuf_iterator<char>());
        Require(bytesA == "before-a" && bytesB == "before-b",
            "Interrupted multi-file Undo did not restore every before-image.");
    }

    // An unpublished PREPARING directory may contain partial backups or a torn
    // journal, but it is not authoritative and must be discarded on restart.
    const auto preparingCrashRoot = root / L"PreparingCrashRecovery";
    const auto preparingDirectory = preparingCrashRoot / L".gplatform" / L"transactions" / L"preparing";
    std::filesystem::create_directories(preparingDirectory / L"before", error);
    Require(!error, "Could not create interrupted PREPARING directory.");
    {
        std::ofstream partialBackup(preparingDirectory / L"before" / L"0.bin",
            std::ios::binary | std::ios::trunc);
        partialBackup << "partial backup";
        std::ofstream partialJournal(preparingDirectory / L"journal.tmp",
            std::ios::binary | std::ios::trunc);
        partialJournal << "GPLATFORM_PROJECT_TXN incomplete";
        Require(static_cast<bool>(partialBackup) && static_cast<bool>(partialJournal),
            "Could not create interrupted PREPARING artifacts.");
    }
    Require(ProjectFileTransactionStore::Recover(preparingCrashRoot) &&
        !std::filesystem::exists(preparingDirectory),
        "Recovery did not discard an unpublished PREPARING directory.");

    // The generic cooker retains full-project packaging. The export service below
    // selects reachable assets while preserving every project Scene and Timeline.
    const auto packagePath = root / L"Exports" / L"Project.gpack";
    std::string packageError;
    Require(AssetCooker::CookProject(manifestPath, packagePath, &packageError),
        packageError.empty() ? "Project package export failed." : packageError.c_str());
    const auto extractedPath = root / L"Extracted";
    Require(AssetCooker::ExtractPackage(packagePath, extractedPath, &packageError),
        packageError.empty() ? "Project package extraction failed." : packageError.c_str());
    Require(std::filesystem::is_regular_file(extractedPath / L"Project.gproj") &&
        std::filesystem::is_regular_file(extractedPath / L"Scenes" / L"Main.gscene") &&
        std::filesystem::is_regular_file(extractedPath / L"Timelines" / L"Main.gtimeline") &&
        std::filesystem::is_regular_file(extractedPath / L"Assets" / L"source.obj") &&
        std::filesystem::is_regular_file(extractedPath / L"Assets" / L"soldier.mtl") &&
        std::filesystem::is_regular_file(extractedPath / L"Assets" / L"textures" / L"albedo.bin") &&
        std::filesystem::is_regular_file(extractedPath / L".gplatform-assets"),
        "Cooked package omitted project-critical files, Timeline, or asset index.");
    ProjectManager extractedProject;
    Require(extractedProject.Open(extractedPath / L"Project.gproj"),
        "Extracted package manifest could not be reopened as a standalone project.");
    GPlatform::Scene::Scene extractedScene;
    Require(GPlatform::Scene::SceneSerializer::Load(extractedScene,
        extractedPath / L"Scenes" / L"Main.gscene"),
        "Extracted package startup Scene could not be reopened.");
    GPlatform::Timeline::TimelineEngine extractedTimeline;
    Require(GPlatform::Timeline::TimelineSerializer::Load(extractedTimeline,
        extractedPath / L"Timelines" / L"Main.gtimeline"),
        "Extracted package startup Timeline could not be reopened.");

    // Version-2 packages verify each entry with SHA-256 while extracting.
    const auto tamperedPackage = root / L"Exports" / L"Tampered.gpack";
    std::filesystem::copy_file(packagePath, tamperedPackage,
        std::filesystem::copy_options::overwrite_existing, error);
    Require(!error, "Could not copy package for integrity test.");
    {
        std::fstream file(tamperedPackage, std::ios::binary | std::ios::in | std::ios::out);
        Require(static_cast<bool>(file), "Could not open package integrity fixture.");
        file.seekg(-1, std::ios::end);
        char value = 0;
        file.read(&value, 1);
        Require(static_cast<bool>(file), "Could not read package integrity fixture.");
        value ^= 0x5a;
        file.seekp(-1, std::ios::end);
        file.write(&value, 1);
        Require(static_cast<bool>(file), "Could not tamper package integrity fixture.");
    }
    const auto tamperedOutput = root / L"TamperedExtract";
    Require(!AssetCooker::ExtractPackage(tamperedPackage, tamperedOutput, &packageError),
        "Package extraction accepted an entry with a mismatched SHA-256 digest.");
    Require(!std::filesystem::exists(tamperedOutput),
        "Failed integrity verification published a partial extracted project.");

    // An indexed but unreferenced asset must not be copied into an explicit dependency export.
    const auto orphanAssetPath = root / L"Assets" / L"orphan.bin";
    {
        std::ofstream orphan(orphanAssetPath, std::ios::binary | std::ios::trunc);
        orphan << "unreferenced asset";
        Require(static_cast<bool>(orphan), "Could not create unreferenced asset fixture.");
    }

    // Non-startup project documents are part of the export contract too. Exercise
    // every Scene reference family and enabled/disabled Timeline clips in nested folders.
    const auto additionalScenePath = root / L"Scenes" / L"Nested" / L"Additional.gscene";
    std::filesystem::create_directories(additionalScenePath.parent_path(), error);
    Require(!error, "Could not create nested Scene fixture directory.");
    GPlatform::Scene::Scene additionalScene;
    const auto additionalEntity = additionalScene.world.CreateEntity("Complete export references");
    additionalScene.world.AddComponent<GPlatform::Scene::ModelComponent>(additionalEntity,
        GPlatform::Scene::ModelComponent{stableAssetId});
    additionalScene.world.AddComponent<GPlatform::Scene::MaterialComponent>(additionalEntity,
        GPlatform::Scene::MaterialComponent{stableAssetId});
    additionalScene.world.AddComponent<GPlatform::Scene::TextureComponent>(additionalEntity,
        GPlatform::Scene::TextureComponent{stableAssetId});
    GPlatform::Scene::AudioSourceSettings additionalAudioSource;
    additionalAudioSource.sourceId = "export-audio-source";
    additionalAudioSource.displayName = "Export audio";
    additionalAudioSource.assetGuid = stableAssetId;
    GPlatform::Scene::AudioSourceComponent additionalAudio;
    additionalAudio.sources.push_back(additionalAudioSource);
    additionalScene.world.AddComponent<GPlatform::Scene::AudioSourceComponent>(additionalEntity, additionalAudio);
    Require(GPlatform::Scene::SceneSerializer::Save(additionalScene, additionalScenePath),
        "Could not persist nested Scene export fixture.");

    const auto additionalTimelinePath = root / L"Timelines" / L"Nested" / L"Additional.gtimeline";
    std::filesystem::create_directories(additionalTimelinePath.parent_path(), error);
    Require(!error, "Could not create nested Timeline fixture directory.");
    GPlatform::Timeline::TimelineEngine additionalTimeline;
    Require(additionalTimeline.SetDuration(10 * GPlatform::Timeline::TicksPerSecond),
        "Could not set nested Timeline duration.");
    const auto additionalTrack = additionalTimeline.AddTrack(
        GPlatform::Timeline::TrackType::Audio, "Export audio");
    Require(additionalTrack.has_value(), "Could not create nested Timeline track.");
    Require(additionalTimeline.AddClip(*additionalTrack, stableAssetId, 0, 100, 0).has_value() &&
        additionalTimeline.AddClip(*additionalTrack, stableAssetId, 100, 200, 100).has_value(),
        "Could not create nested Timeline asset references.");
    auto additionalTimelineState = additionalTimeline.Snapshot();
    additionalTimelineState.clips.back().enabled = false;
    Require(additionalTimeline.ReplaceState(additionalTimelineState),
        "Could not create a disabled Timeline asset-reference fixture.");
    Require(GPlatform::Timeline::TimelineSerializer::Save(additionalTimeline, additionalTimelinePath),
        "Could not persist nested Timeline export fixture.");

    // Exercise the asynchronous export service and its durable manifest/report.
    const auto asyncPackage = root / L"Exports" / L"AsyncProject.gpack";
    ProjectExportService exportService;
    Require(exportService.StartExport(manifestPath, asyncPackage),
        "ProjectExportService refused a valid export job.");
    exportService.Wait();
    const auto exportSnapshot = exportService.Snapshot();
    Require(exportSnapshot.status == ExportJobStatus::Completed &&
        exportSnapshot.progress == 1.0 && std::filesystem::is_regular_file(asyncPackage),
        "Asynchronous project export did not complete and publish its package.");
    Require(std::filesystem::is_regular_file(exportSnapshot.manifestPath) &&
        std::filesystem::is_regular_file(exportSnapshot.reportPath) &&
        exportSnapshot.dependencies.size() == 3,
        "Export service omitted recursively resolved dependencies, manifest, or report.");
    const auto findDependency = [&](const std::filesystem::path& path) -> const ExportDependency* {
        const auto found = std::find_if(exportSnapshot.dependencies.begin(), exportSnapshot.dependencies.end(),
            [&](const ExportDependency& dependency) { return dependency.relativePath == path; });
        return found == exportSnapshot.dependencies.end() ? nullptr : &*found;
    };
    const auto* exportedModel = findDependency(std::filesystem::path(L"Assets/source.obj"));
    const auto* exportedMaterial = findDependency(std::filesystem::path(L"Assets/soldier.mtl"));
    const auto* exportedTexture = findDependency(std::filesystem::path(L"Assets/textures/albedo.bin"));
    Require(exportedModel && exportedMaterial && exportedTexture &&
        exportedModel->sha256.size() == 64 && exportedMaterial->sha256.size() == 64 &&
        exportedTexture->sha256.size() == 64 &&
        exportedModel->dependencies.size() == 1 &&
        exportedModel->dependencies.front() == exportedMaterial->assetId &&
        exportedMaterial->dependencies.size() == 1 &&
        exportedMaterial->dependencies.front() == exportedTexture->assetId,
        "Recursive dependency graph did not preserve the OBJ -> MTL -> texture chain.");
    const auto tamperedManifestPackage = root / L"Exports" / L"TamperedManifest.gpack";
    std::filesystem::copy_file(asyncPackage, tamperedManifestPackage,
        std::filesystem::copy_options::overwrite_existing, error);
    Require(!error, "Could not copy v3 package for embedded manifest integrity test.");
    {
        std::fstream file(tamperedManifestPackage, std::ios::binary | std::ios::in | std::ios::out);
        Require(static_cast<bool>(file), "Could not open embedded manifest integrity fixture.");
        file.seekg(-1, std::ios::end);
        char value = 0;
        file.read(&value, 1);
        Require(static_cast<bool>(file), "Could not read embedded manifest integrity fixture.");
        value ^= 0x33;
        file.seekp(-1, std::ios::end);
        file.write(&value, 1);
        Require(static_cast<bool>(file), "Could not tamper embedded manifest integrity fixture.");
    }
    const auto tamperedManifestOutput = root / L"TamperedManifestExtract";
    Require(!AssetCooker::ExtractPackage(tamperedManifestPackage, tamperedManifestOutput, &packageError) &&
        !std::filesystem::exists(tamperedManifestOutput),
        "Package extraction accepted a modified embedded export manifest.");

    const auto asyncExtractedPath = root / L"AsyncExtracted";
    Require(AssetCooker::ExtractPackage(asyncPackage, asyncExtractedPath, &packageError),
        packageError.empty() ? "Asynchronous package extraction failed." : packageError.c_str());
    Require(std::filesystem::is_regular_file(asyncExtractedPath / L"GPlatformExportManifest.json"),
        "Export package did not carry its verified dependency manifest internally.");
    {
        std::ifstream embedded(asyncExtractedPath / L"GPlatformExportManifest.json", std::ios::binary);
        const std::string contents((std::istreambuf_iterator<char>(embedded)), std::istreambuf_iterator<char>());
        Require(contents.find("gplatform.export-manifest.v1") != std::string::npos,
            "Embedded export manifest schema was not preserved.");
    }
    Require(ProjectExportService::VerifyEmbeddedManifest(asyncExtractedPath, &packageError),
        packageError.empty() ? "Player rejected a valid embedded export manifest." : packageError.c_str());
    Require(std::filesystem::is_regular_file(asyncExtractedPath / L"Scenes" / L"Nested" / L"Additional.gscene") &&
        std::filesystem::is_regular_file(asyncExtractedPath / L"Timelines" / L"Nested" / L"Additional.gtimeline"),
        "Explicit dependency export omitted non-startup nested Scene or Timeline documents.");
    GPlatform::Scene::Scene importedAdditionalScene;
    Require(GPlatform::Scene::SceneSerializer::Load(importedAdditionalScene,
        asyncExtractedPath / L"Scenes" / L"Nested" / L"Additional.gscene"),
        "Imported nested Scene could not be deserialized.");
    const auto* importedModel = importedAdditionalScene.world.GetComponent<GPlatform::Scene::ModelComponent>(additionalEntity);
    const auto* importedMaterial = importedAdditionalScene.world.GetComponent<GPlatform::Scene::MaterialComponent>(additionalEntity);
    const auto* importedTexture = importedAdditionalScene.world.GetComponent<GPlatform::Scene::TextureComponent>(additionalEntity);
    const auto* importedAudio = importedAdditionalScene.world.GetComponent<GPlatform::Scene::AudioSourceComponent>(additionalEntity);
    Require(importedModel && importedModel->assetGuid == stableAssetId &&
        importedMaterial && importedMaterial->assetGuid == stableAssetId &&
        importedTexture && importedTexture->assetGuid == stableAssetId &&
        importedAudio && importedAudio->sources.size() == 1 &&
        importedAudio->sources.front().assetGuid == stableAssetId,
        "Round-trip import did not preserve every Scene asset-reference component.");
    GPlatform::Timeline::TimelineEngine importedAdditionalTimeline;
    Require(GPlatform::Timeline::TimelineSerializer::Load(importedAdditionalTimeline,
        asyncExtractedPath / L"Timelines" / L"Nested" / L"Additional.gtimeline"),
        "Imported nested Timeline could not be deserialized.");
    const auto importedTimelineState = importedAdditionalTimeline.Snapshot();
    Require(importedTimelineState.clips.size() == 2 &&
        std::any_of(importedTimelineState.clips.begin(), importedTimelineState.clips.end(),
            [&](const auto& clip) { return clip.enabled && clip.assetId == stableAssetId; }) &&
        std::any_of(importedTimelineState.clips.begin(), importedTimelineState.clips.end(),
            [&](const auto& clip) { return !clip.enabled && clip.assetId == stableAssetId; }),
        "Round-trip import did not preserve enabled and disabled Timeline asset references.");
    Require(!std::filesystem::exists(asyncExtractedPath / L"Assets" / L"orphan.bin"),
        "Explicit dependency cooking included an unreferenced asset.");
    const auto verifiedTexture = asyncExtractedPath / L"Assets" / L"textures" / L"albedo.bin";
    {
        std::ofstream tamper(verifiedTexture, std::ios::binary | std::ios::app);
        tamper << "tamper";
    }
    Require(!ProjectExportService::VerifyEmbeddedManifest(asyncExtractedPath, &packageError),
        "Player manifest verification accepted a modified packaged dependency.");
    std::filesystem::copy_file(root / L"Assets" / L"textures" / L"albedo.bin", verifiedTexture,
        std::filesystem::copy_options::overwrite_existing, error);
    Require(!error, "Could not restore the verified texture fixture.");
    GPlatform::Scene::Scene tamperedScene;
    Require(GPlatform::Scene::SceneSerializer::Load(tamperedScene, asyncExtractedPath / L"Scenes" / L"Main.gscene"),
        "Could not load scene for Player manifest reference validation.");
    const auto invalidReferenceEntity = tamperedScene.world.CreateEntity("Unlisted manifest dependency");
    tamperedScene.world.AddComponent<GPlatform::Scene::ModelComponent>(invalidReferenceEntity,
        GPlatform::Scene::ModelComponent{"missing-manifest-asset-guid"});
    Require(GPlatform::Scene::SceneSerializer::Save(tamperedScene, asyncExtractedPath / L"Scenes" / L"Main.gscene"),
        "Could not persist missing-manifest-reference fixture.");
    Require(!ProjectExportService::VerifyEmbeddedManifest(asyncExtractedPath, &packageError),
        "Player accepted a scene reference that was absent from the embedded dependency manifest.");

    // The same reference audit must cover every non-startup Scene and Timeline,
    // including references on disabled Timeline clips.
    GPlatform::Scene::Scene invalidAdditionalScene;
    Require(GPlatform::Scene::SceneSerializer::Load(invalidAdditionalScene,
        asyncExtractedPath / L"Scenes" / L"Nested" / L"Additional.gscene"),
        "Could not load nested Scene for reference-integrity test.");
    const auto invalidAdditionalEntity = invalidAdditionalScene.world.CreateEntity("Missing nested reference");
    invalidAdditionalScene.world.AddComponent<GPlatform::Scene::TextureComponent>(invalidAdditionalEntity,
        GPlatform::Scene::TextureComponent{"missing-nested-scene-asset"});
    Require(GPlatform::Scene::SceneSerializer::Save(invalidAdditionalScene,
        asyncExtractedPath / L"Scenes" / L"Nested" / L"Additional.gscene") &&
        !ProjectExportService::VerifyEmbeddedManifest(asyncExtractedPath, &packageError),
        "Player accepted an unresolved asset reference in a non-startup Scene.");
    Require(GPlatform::Scene::SceneSerializer::Save(importedAdditionalScene,
        asyncExtractedPath / L"Scenes" / L"Nested" / L"Additional.gscene"),
        "Could not restore nested Scene after reference-integrity test.");

    GPlatform::Timeline::TimelineEngine invalidAdditionalTimeline;
    Require(GPlatform::Timeline::TimelineSerializer::Load(invalidAdditionalTimeline,
        asyncExtractedPath / L"Timelines" / L"Nested" / L"Additional.gtimeline"),
        "Could not load nested Timeline for reference-integrity test.");
    const auto invalidTimelineTrack = invalidAdditionalTimeline.AddTrack(
        GPlatform::Timeline::TrackType::Audio, "Missing asset");
    Require(invalidTimelineTrack.has_value(), "Could not create invalid Timeline test track.");
    const auto invalidTimelineClip = invalidAdditionalTimeline.AddClip(
        *invalidTimelineTrack, "missing-nested-timeline-asset", 0, 100, 0);
    Require(invalidTimelineClip.has_value(), "Could not create invalid Timeline asset reference.");
    auto invalidTimelineState = invalidAdditionalTimeline.Snapshot();
    invalidTimelineState.clips.back().enabled = false;
    Require(invalidAdditionalTimeline.ReplaceState(invalidTimelineState) &&
        GPlatform::Timeline::TimelineSerializer::Save(invalidAdditionalTimeline,
            asyncExtractedPath / L"Timelines" / L"Nested" / L"Additional.gtimeline") &&
        !ProjectExportService::VerifyEmbeddedManifest(asyncExtractedPath, &packageError),
        "Player accepted an unresolved asset reference on a disabled non-startup Timeline clip.");

    // Export must reject unresolved references in non-startup content before publishing.
    GPlatform::Scene::Scene invalidSourceAdditionalScene;
    Require(GPlatform::Scene::SceneSerializer::Load(invalidSourceAdditionalScene, additionalScenePath),
        "Could not load source nested Scene for export validation.");
    const auto invalidSourceEntity = invalidSourceAdditionalScene.world.CreateEntity("Missing source reference");
    invalidSourceAdditionalScene.world.AddComponent<GPlatform::Scene::MaterialComponent>(invalidSourceEntity,
        GPlatform::Scene::MaterialComponent{"missing-source-scene-asset"});
    Require(GPlatform::Scene::SceneSerializer::Save(invalidSourceAdditionalScene, additionalScenePath),
        "Could not persist invalid source nested Scene.");
    const auto invalidNestedScenePackage = root / L"Exports" / L"InvalidNestedScene.gpack";
    Require(exportService.StartExport(manifestPath, invalidNestedScenePackage),
        "Could not queue invalid nested Scene export.");
    exportService.Wait();
    const auto invalidNestedSceneSnapshot = exportService.Snapshot();
    Require(invalidNestedSceneSnapshot.status == ExportJobStatus::Failed &&
        invalidNestedSceneSnapshot.error.find("missing-source-scene-asset") != std::string::npos &&
        !std::filesystem::exists(invalidNestedScenePackage),
        "Exporter published a package with an unresolved reference in a non-startup Scene.");
    Require(GPlatform::Scene::SceneSerializer::Save(additionalScene, additionalScenePath),
        "Could not restore nested Scene after export validation test.");

    GPlatform::Timeline::TimelineEngine invalidSourceAdditionalTimeline;
    Require(GPlatform::Timeline::TimelineSerializer::Load(invalidSourceAdditionalTimeline, additionalTimelinePath),
        "Could not load source nested Timeline for export validation.");
    const auto invalidSourceTrack = invalidSourceAdditionalTimeline.AddTrack(
        GPlatform::Timeline::TrackType::Audio, "Missing source media");
    Require(invalidSourceTrack.has_value(), "Could not create invalid source Timeline track.");
    Require(invalidSourceAdditionalTimeline.AddClip(*invalidSourceTrack,
        "missing-source-timeline-asset", 0, 100, 0).has_value(),
        "Could not create invalid source Timeline asset reference.");
    auto invalidSourceTimelineState = invalidSourceAdditionalTimeline.Snapshot();
    invalidSourceTimelineState.clips.back().enabled = false;
    Require(invalidSourceAdditionalTimeline.ReplaceState(invalidSourceTimelineState) &&
        GPlatform::Timeline::TimelineSerializer::Save(invalidSourceAdditionalTimeline, additionalTimelinePath),
        "Could not persist disabled unresolved source Timeline reference.");
    const auto invalidNestedTimelinePackage = root / L"Exports" / L"InvalidNestedTimeline.gpack";
    Require(exportService.StartExport(manifestPath, invalidNestedTimelinePackage),
        "Could not queue invalid nested Timeline export.");
    exportService.Wait();
    const auto invalidNestedTimelineSnapshot = exportService.Snapshot();
    Require(invalidNestedTimelineSnapshot.status == ExportJobStatus::Failed &&
        invalidNestedTimelineSnapshot.error.find("missing-source-timeline-asset") != std::string::npos &&
        !std::filesystem::exists(invalidNestedTimelinePackage),
        "Exporter published a package with an unresolved disabled non-startup Timeline reference.");
    Require(GPlatform::Timeline::TimelineSerializer::Save(additionalTimeline, additionalTimelinePath),
        "Could not restore nested Timeline after export validation test.");

    // A cyclic glTF-to-glTF reference chain must fail before the cooker publishes a package.
    const auto cycleAPath = root / L"Assets" / L"cycle-a.gltf";
    const auto cycleBPath = root / L"Assets" / L"cycle-b.gltf";
    {
        std::ofstream a(cycleAPath, std::ios::binary | std::ios::trunc);
        a << R"({"buffers":[{"uri":"cycle-b.gltf"}]})";
        std::ofstream b(cycleBPath, std::ios::binary | std::ios::trunc);
        b << R"({"buffers":[{"uri":"cycle-a.gltf"}]})";
        Require(static_cast<bool>(a) && static_cast<bool>(b), "Could not create cyclic glTF fixtures.");
    }
    AssetRegistry cycleRegistry;
    Require(cycleRegistry.Scan(root, L"Assets"), "Could not index cyclic glTF fixtures.");
    const auto* cycleAsset = cycleRegistry.FindByPath(std::filesystem::path(L"Assets/cycle-a.gltf"));
    Require(cycleAsset != nullptr, "Cyclic glTF root was not indexed.");
    const auto cycleEntity = dependencyScene.world.CreateEntity("Cyclic dependency root");
    dependencyScene.world.AddComponent<GPlatform::Scene::ModelComponent>(cycleEntity,
        GPlatform::Scene::ModelComponent{cycleAsset->id});
    Require(GPlatform::Scene::SceneSerializer::Save(dependencyScene, root / L"Scenes" / L"Main.gscene"),
        "Could not persist cyclic dependency fixture.");
    const auto cyclePackage = root / L"Exports" / L"Cycle.gpack";
    Require(exportService.StartExport(manifestPath, cyclePackage), "Could not queue cyclic dependency export.");
    exportService.Wait();
    const auto cycleSnapshot = exportService.Snapshot();
    Require(cycleSnapshot.status == ExportJobStatus::Failed &&
        cycleSnapshot.error.find("cycle") != std::string::npos &&
        !std::filesystem::exists(cyclePackage),
        "Dependency resolver did not reject a recursive asset cycle before packaging.");

    // Missing nested references are a hard validation error, never silently omitted.
    Require(dependencyScene.world.DestroyEntity(cycleEntity), "Could not remove cyclic dependency entity.");
    const auto brokenModelPath = root / L"Assets" / L"broken.obj";
    {
        std::ofstream broken(brokenModelPath, std::ios::binary | std::ios::trunc);
        broken << "mtllib missing-material.mtl\no Broken\n";
        Require(static_cast<bool>(broken), "Could not create missing-reference OBJ fixture.");
    }
    AssetRegistry missingRegistry;
    Require(missingRegistry.Scan(root, L"Assets"), "Could not index missing-reference fixture.");
    const auto* brokenAsset = missingRegistry.FindByPath(std::filesystem::path(L"Assets/broken.obj"));
    Require(brokenAsset != nullptr, "Missing-reference OBJ root was not indexed.");
    const auto brokenEntity = dependencyScene.world.CreateEntity("Missing dependency root");
    dependencyScene.world.AddComponent<GPlatform::Scene::ModelComponent>(brokenEntity,
        GPlatform::Scene::ModelComponent{brokenAsset->id});
    Require(GPlatform::Scene::SceneSerializer::Save(dependencyScene, root / L"Scenes" / L"Main.gscene"),
        "Could not persist missing dependency fixture.");
    const auto missingPackage = root / L"Exports" / L"Missing.gpack";
    Require(exportService.StartExport(manifestPath, missingPackage), "Could not queue missing dependency export.");
    exportService.Wait();
    const auto missingSnapshot = exportService.Snapshot();
    Require(missingSnapshot.status == ExportJobStatus::Failed &&
        missingSnapshot.error.find("Missing nested dependency") != std::string::npos &&
        !std::filesystem::exists(missingPackage),
        "Dependency resolver silently accepted a missing nested asset reference.");
    Require(dependencyScene.world.DestroyEntity(brokenEntity),
        "Could not remove missing-reference test entity.");
    Require(GPlatform::Scene::SceneSerializer::Save(dependencyScene, root / L"Scenes" / L"Main.gscene"),
        "Could not restore startup scene after dependency failure tests.");
    std::filesystem::remove(cycleAPath, error);
    Require(!error, "Could not remove cycle-a test asset.");
    std::filesystem::remove(cycleBPath, error);
    Require(!error, "Could not remove cycle-b test asset.");
    std::filesystem::remove(brokenModelPath, error);
    Require(!error, "Could not remove broken model test asset.");
    std::filesystem::remove(orphanAssetPath, error);
    Require(!error, "Could not remove unreferenced asset test fixture.");
    AssetRegistry restoredRegistry;
    Require(restoredRegistry.Scan(root, L"Assets") && restoredRegistry.GetAssets().size() == 3,
        "Could not restore the original three-asset registry after resolver tests.");

    // Cancellation is observed inside the actual byte-copy loop, not only between phases.
    const auto packageSizeBeforeCancel = std::filesystem::file_size(packagePath);
    AssetCookOptions cancelOptions;
    std::size_t progressCallbacks = 0;
    cancelOptions.onProgress = [&](std::uint64_t, std::uint64_t) { return ++progressCallbacks < 3; };
    Require(!AssetCooker::CookProject(manifestPath, packagePath, cancelOptions, &packageError),
        "AssetCooker ignored cancellation during the byte-copy loop.");
    Require(progressCallbacks >= 3,
        "AssetCooker did not report progress after processing actual file bytes.");
    Require(std::filesystem::file_size(packagePath) == packageSizeBeforeCancel,
        "Cancelled cooking replaced the previously published package.");

    // Failed exports must not replace the last valid package.
    const auto validPackageSize = std::filesystem::file_size(packagePath);
    const auto invalidExportPath = root / L"InvalidExport";
    std::filesystem::create_directories(invalidExportPath, error);
    Require(!error, "Could not create invalid export fixture.");
    const auto invalidManifestPath = invalidExportPath / L"Invalid.gproj";
    {
        std::ofstream invalidManifest(invalidManifestPath, std::ios::binary | std::ios::trunc);
        invalidManifest << "not a project manifest";
        Require(static_cast<bool>(invalidManifest), "Could not write invalid export fixture.");
    }
    Require(!AssetCooker::CookProject(invalidManifestPath, packagePath, &packageError),
        "Cooker accepted an invalid project manifest.");
    Require(std::filesystem::file_size(packagePath) == validPackageSize,
        "Failed export changed the previously valid package.");

    // Extraction refuses an existing destination and leaves its contents intact.
    const auto protectedOutput = root / L"ProtectedOutput";
    std::filesystem::create_directories(protectedOutput, error);
    Require(!error, "Could not create protected extraction fixture.");
    {
        std::ofstream marker(protectedOutput / L"keep.txt", std::ios::binary | std::ios::trunc);
        marker << "preserve";
        Require(static_cast<bool>(marker), "Could not create protected extraction marker.");
    }
    Require(!AssetCooker::ExtractPackage(packagePath, protectedOutput, &packageError),
        "Package extraction overwrote an existing destination.");
    Require(std::filesystem::is_regular_file(protectedOutput / L"keep.txt"),
        "Failed extraction modified pre-existing destination data.");

    GPlatform::Timeline::TimelineEngine timelineBackup;
    Require(GPlatform::Timeline::TimelineSerializer::Load(timelineBackup,
        std::filesystem::path(timelinePath.wstring() + L".bak")),
        "Previous Timeline backup could not be reopened.");
    Require(timelineBackup.Snapshot().name == "Persisted timeline",
        "Timeline backup does not contain the previous committed revision.");

    const auto assetsDirectory = root / L"Assets";
    const auto displacedAssetsDirectory = root / L"Assets.saved";
    std::filesystem::rename(assetsDirectory, displacedAssetsDirectory, error);
    Require(!error, "Could not prepare asset-index failure fixture.");
    {
        std::ofstream blocker(assetsDirectory, std::ios::binary | std::ios::trunc);
        blocker << "not a directory";
        Require(static_cast<bool>(blocker), "Could not create asset-index failure fixture.");
    }
    Require(timeline.SetName("This revision must roll back"),
        "Could not create failed-save Timeline revision.");
    Require(!ProjectDocument::Save(manager, timeline, assets, timelinePath),
        "ProjectDocument save unexpectedly succeeded with an invalid Assets directory.");
    std::filesystem::remove(assetsDirectory, error);
    Require(!error, "Could not remove asset-index failure fixture.");
    std::filesystem::rename(displacedAssetsDirectory, assetsDirectory, error);
    Require(!error, "Could not restore Assets directory after failure fixture.");
    GPlatform::Timeline::TimelineEngine rolledBackTimeline;
    Require(GPlatform::Timeline::TimelineSerializer::Load(rolledBackTimeline, timelinePath) &&
        rolledBackTimeline.Snapshot().name == "Second committed timeline",
        "Failed coordinated save did not restore the last committed Timeline.");

    ProjectManager reopenedDocument;
    GPlatform::Timeline::TimelineEngine reopenedTimeline;
    AssetRegistry reopenedAssets;
    std::filesystem::path reopenedTimelinePath;
    Require(ProjectDocument::Load(reopenedDocument, reopenedTimeline, reopenedAssets,
        manifestPath, reopenedTimelinePath), "Coordinated ProjectDocument load failed.");
    const auto reopenedState = reopenedTimeline.Snapshot();
    Require(reopenedTimelinePath == timelinePath, "ProjectDocument did not restore the Timeline path.");
    Require(reopenedState.name == "Second committed timeline" && reopenedState.tracks.size() == 1,
        "Timeline state did not survive a new ProjectDocument session.");
    Require(reopenedAssets.GetAssets().size() == 3 &&
        reopenedAssets.FindByPath(std::filesystem::path(L"Assets/source.obj")) != nullptr &&
        reopenedAssets.FindByPath(std::filesystem::path(L"Assets/source.obj"))->id == stableAssetId,
        "Asset identity was not preserved across a new ProjectDocument session.");

    const auto badProjectRoot = root / L"InvalidDocument";
    const auto badManifestPath = badProjectRoot / L"InvalidDocument.gproj";
    ProjectManager badProject;
    Require(badProject.Create(badManifestPath, L"Invalid document fixture"),
        "Could not create invalid-document fixture.");
    Require(badProject.SetStartTimeline(L"Timelines/Missing.gtimeline") && badProject.Save(),
        "Could not configure missing Timeline fixture.");
    const auto activeProjectPath = reopenedDocument.GetManifestPath();
    Require(!ProjectDocument::Load(reopenedDocument, reopenedTimeline, reopenedAssets,
        badManifestPath, reopenedTimelinePath),
        "ProjectDocument accepted a project with a missing Timeline.");
    Require(reopenedDocument.GetManifestPath() == activeProjectPath &&
        reopenedTimeline.Snapshot().name == "Second committed timeline",
        "Failed ProjectDocument load changed the active session.");

    // Recovery is a separate snapshot and must restore without damaging the saved Timeline.
    Require(reopenedTimeline.SetName("Unsaved recovery state"),
        "Could not mutate Timeline for recovery test.");
    AutoSaveService autoSave;
    Require(autoSave.SaveIfChanged(root, reopenedTimeline),
        "Timeline auto-save snapshot could not be written.");
    GPlatform::Timeline::TimelineEngine recoveredTimeline;
    Require(ProjectRecoveryService::Restore(root, recoveredTimeline),
        "Timeline recovery snapshot could not be restored.");
    Require(recoveredTimeline.Snapshot().name == "Unsaved recovery state",
        "Recovery restored the wrong Timeline revision.");

    GPlatform::Scene::Scene unsavedScene;
    unsavedScene.id = "recovery-scene";
    unsavedScene.name = L"Recovered Scene";
    const auto entityId = unsavedScene.world.CreateEntity("Unsaved entity");
    Require(entityId != 0, "Could not create recovery scene entity.");
    Require(ProjectRecoveryService::SaveSceneSnapshot(root, unsavedScene),
        "Scene recovery snapshot could not be written.");
    GPlatform::Scene::Scene recoveredScene;
    Require(GPlatform::Scene::SceneSerializer::Load(recoveredScene,
        ProjectRecoveryService::SceneRecoveryPath(root)),
        "Scene recovery snapshot could not be reopened.");
    Require(recoveredScene.name == L"Recovered Scene" &&
        recoveredScene.world.FindEntity(entityId) != nullptr,
        "Scene recovery did not preserve its entities and identity.");

    GPlatform::Scene::SceneManager recoveredSceneManager;
    auto& activeScene = recoveredSceneManager.NewScene(L"Pre-crash scene");
    const auto preservedEntity = activeScene.world.CreateEntity("Preserved entity");
    Require(ProjectRecoveryService::SaveSceneSnapshot(root, activeScene),
        "SceneManager recovery fixture could not be saved.");
    (void)activeScene.world.CreateEntity("Uncommitted in-memory entity");
    Require(ProjectRecoveryService::RestoreSceneSnapshot(root, recoveredSceneManager),
        "SceneManager did not restore the project scene snapshot.");
    Require(recoveredSceneManager.GetCurrentScene()->world.FindEntity(preservedEntity) != nullptr &&
        recoveredSceneManager.GetCurrentScene()->world.GetEntities().size() == 1,
        "SceneManager did not atomically replace the active scene from recovery.");

    AssetRegistry recoveryAssets;
    Require(ProjectRecoveryService::RefreshAssetIndex(root, L"Assets", recoveryAssets),
        "Project asset index could not be refreshed during recovery.");
    Require(recoveryAssets.GetAssets().size() == 3 &&
        recoveryAssets.FindByPath(std::filesystem::path(L"Assets/source.obj")) != nullptr &&
        recoveryAssets.FindByPath(std::filesystem::path(L"Assets/source.obj"))->id == stableAssetId,
        "Asset identity was not preserved during recovery.");

    GPlatform::Timeline::TimelineEngine coordinatedTimeline;
    GPlatform::Scene::SceneManager coordinatedScenes;
    (void)coordinatedScenes.NewScene(L"Before coordinated recovery");
    AssetRegistry coordinatedAssets;
    const auto assetsDirectoryForRecovery = root / L"Assets";
    const auto displacedAssetsForRecovery = root / L"Assets.recovery-test";
    std::filesystem::rename(assetsDirectoryForRecovery, displacedAssetsForRecovery, error);
    Require(!error, "Could not prepare coordinated-recovery failure fixture.");
    {
        std::ofstream blocker(assetsDirectoryForRecovery, std::ios::binary | std::ios::trunc);
        blocker << "not a directory";
        Require(static_cast<bool>(blocker), "Could not create coordinated-recovery failure fixture.");
    }
    const auto originalSceneName = coordinatedScenes.GetCurrentScene()->name;
    const auto originalTimelineName = coordinatedTimeline.Snapshot().name;
    Require(!ProjectRecoveryService::RestoreProjectState(root, coordinatedTimeline,
        coordinatedScenes, coordinatedAssets, L"Assets"),
        "Coordinated recovery accepted an invalid asset directory.");
    Require(coordinatedScenes.GetCurrentScene()->name == originalSceneName &&
        coordinatedTimeline.Snapshot().name == originalTimelineName &&
        coordinatedAssets.GetAssets().empty(),
        "Failed coordinated recovery partially published candidate state.");
    std::filesystem::remove(assetsDirectoryForRecovery, error);
    Require(!error, "Could not remove coordinated-recovery failure fixture.");
    std::filesystem::rename(displacedAssetsForRecovery, assetsDirectoryForRecovery, error);
    Require(!error, "Could not restore Assets directory after coordinated-recovery fixture.");
    Require(ProjectRecoveryService::RestoreProjectState(root, coordinatedTimeline,
        coordinatedScenes, coordinatedAssets, L"Assets"),
        "Coordinated project recovery did not restore all persisted components.");
    Require(coordinatedTimeline.Snapshot().name == "Unsaved recovery state" &&
        coordinatedScenes.GetCurrentScene()->name == L"Recovered Scene" &&
        coordinatedScenes.GetCurrentScene()->world.FindEntity(entityId) != nullptr &&
        coordinatedAssets.GetAssets().size() == 3 &&
        coordinatedAssets.FindByPath(std::filesystem::path(L"Assets/source.obj")) != nullptr &&
        coordinatedAssets.FindByPath(std::filesystem::path(L"Assets/source.obj"))->id == stableAssetId,
        "Coordinated recovery did not publish Scene, Timeline and assets as one state.");

    ProjectRecoveryService::DiscardTimeline(root);
    Require(ProjectRecoveryService::HasRecovery(root),
        "Clearing Timeline recovery also removed the unsaved scene snapshot.");
    ProjectRecoveryService::DiscardScene(root);
    Require(!ProjectRecoveryService::HasRecovery(root),
        "Scene recovery snapshot was not discarded after the test.");

    // Full vertical slice: GUID-only Model/Material/Texture/Audio Scene references
    // and a stale, path-backed Timeline reference are rebound through one RebindPlan,
    // committed as a multi-document transaction, reopened, then undone from disk.
    const auto rebindTexturePath = root / L"Assets" / L"rebind.png";
    const auto rebindAudioPath = root / L"Assets" / L"rebind.wav";
    {
        std::ofstream texture(rebindTexturePath, std::ios::binary | std::ios::trunc);
        texture << "rebind texture payload";
        Require(static_cast<bool>(texture), "Could not create rebind texture fixture.");
        std::ofstream audio(rebindAudioPath, std::ios::binary | std::ios::trunc);
        audio << "rebind audio payload";
        Require(static_cast<bool>(audio), "Could not create rebind audio fixture.");
    }
    Require(assets.Scan(root, L"Assets"), "Could not refresh Registry before durable rebind test.");
    const auto rebindSnapshot = assets.CaptureSnapshot();
    Require(rebindSnapshot != nullptr, "Could not capture Registry for Scene component fixtures.");
    const auto* rebindMaterialRecord = rebindSnapshot->FindByPath(L"Assets/soldier.mtl");
    const auto* rebindTextureRecord = rebindSnapshot->FindByPath(L"Assets/rebind.png");
    const auto* rebindAudioRecord = rebindSnapshot->FindByPath(L"Assets/rebind.wav");
    Require(rebindMaterialRecord && rebindTextureRecord && rebindAudioRecord,
        "Could not find Material, Texture and Audio fixtures in AssetRegistry.");

    GPlatform::Scene::Scene rebindScene;
    const auto rebindEntity = rebindScene.world.CreateEntity("Rebind model");
    GPlatform::Scene::ModelComponent rebindModel{stableAssetId};
    GPlatform::Scene::MaterialComponent rebindMaterial{rebindMaterialRecord->id};
    GPlatform::Scene::TextureComponent rebindTexture{rebindTextureRecord->id};
    GPlatform::Scene::AudioSourceSettings rebindAudioSource;
    rebindAudioSource.sourceId = "rebind-audio-source";
    rebindAudioSource.displayName = "Rebind audio";
    rebindAudioSource.assetGuid = rebindAudioRecord->id;
    GPlatform::Scene::AudioSourceComponent rebindAudio;
    rebindAudio.sources.push_back(rebindAudioSource);
    rebindScene.world.AddComponent<GPlatform::Scene::ModelComponent>(rebindEntity, rebindModel);
    rebindScene.world.AddComponent<GPlatform::Scene::MaterialComponent>(rebindEntity, rebindMaterial);
    rebindScene.world.AddComponent<GPlatform::Scene::TextureComponent>(rebindEntity, rebindTexture);
    rebindScene.world.AddComponent<GPlatform::Scene::AudioSourceComponent>(rebindEntity, rebindAudio);
    const auto rebindScenePath = root / L"Scenes" / L"Rebind.gscene";
    Require(GPlatform::Scene::SceneSerializer::Save(rebindScene, rebindScenePath),
        "Could not persist the legacy Scene reference fixture.");

    GPlatform::Timeline::TimelineEngine rebindTimeline;
    Require(rebindTimeline.SetDuration(10 * GPlatform::Timeline::TicksPerSecond),
        "Could not set durable rebind Timeline duration.");
    const auto rebindTrack = rebindTimeline.AddTrack(
        GPlatform::Timeline::TrackType::Video, "Rebind video");
    Require(rebindTrack.has_value(), "Could not create durable rebind Timeline track.");
    const auto rebindClip = rebindTimeline.AddClip(*rebindTrack, "legacy-model-guid",
        0, 100, 0);
    Require(rebindClip.has_value(), "Could not create durable rebind Timeline clip.");
    AssetReference timelineLegacyReference;
    timelineLegacyReference.assetGuid = "legacy-model-guid";
    timelineLegacyReference.expectedType = AssetType::Model;
    timelineLegacyReference.lastKnownRelativePath = L"Assets/source.obj";
    timelineLegacyReference.contentSha256 = stableAssetSha;
    Require(rebindTimeline.SetClipAssetReference(*rebindClip, timelineLegacyReference),
        "Could not attach durable AssetReference to Timeline clip.");
    Require(GPlatform::Timeline::TimelineSerializer::Save(rebindTimeline, timelinePath),
        "Could not persist Timeline reference fixture.");

    Require(ProjectDocument::RebindAssetReferences(manager, rebindTimeline, assets,
        {&rebindScene}, {rebindScenePath}, timelinePath),
        "ProjectDocument did not commit the Scene and Timeline RebindPlan.");
    const auto* reboundModel = rebindScene.world.GetComponent<GPlatform::Scene::ModelComponent>(rebindEntity);
    Require(reboundModel && reboundModel->assetGuid == stableAssetId &&
        reboundModel->assetReference.registryNamespace.IsValid() &&
        reboundModel->assetReference.lastKnownRelativePath == std::filesystem::path(L"Assets/source.obj"),
        "Scene component did not receive the resolved durable asset identity.");
    const auto* reboundMaterial = rebindScene.world.GetComponent<GPlatform::Scene::MaterialComponent>(rebindEntity);
    const auto* reboundTexture = rebindScene.world.GetComponent<GPlatform::Scene::TextureComponent>(rebindEntity);
    const auto* reboundAudio = rebindScene.world.GetComponent<GPlatform::Scene::AudioSourceComponent>(rebindEntity);
    Require(reboundMaterial && reboundMaterial->assetReference.assetGuid == rebindMaterialRecord->id &&
        reboundMaterial->assetReference.expectedType == AssetType::Material &&
        reboundTexture && reboundTexture->assetReference.assetGuid == rebindTextureRecord->id &&
        reboundTexture->assetReference.expectedType == AssetType::Texture &&
        reboundAudio && reboundAudio->sources.size() == 1 &&
        reboundAudio->sources.front().assetReference.assetGuid == rebindAudioRecord->id &&
        reboundAudio->sources.front().assetReference.expectedType == AssetType::Audio,
        "Material, Texture or Audio Scene components did not receive durable references.");
    const auto reboundTimelineState = rebindTimeline.Snapshot();
    Require(reboundTimelineState.clips.size() == 1 &&
        reboundTimelineState.clips.front().assetId == stableAssetId &&
        reboundTimelineState.clips.front().assetReference.registryNamespace.IsValid(),
        "Timeline clip did not receive the resolved durable asset identity.");

    ProjectManager rebindRestartedProject;
    GPlatform::Timeline::TimelineEngine rebindRestartedTimeline;
    AssetRegistry rebindRestartedAssets;
    std::filesystem::path rebindLoadedTimeline;
    Require(ProjectDocument::Load(rebindRestartedProject, rebindRestartedTimeline,
        rebindRestartedAssets, manifestPath, rebindLoadedTimeline),
        "Could not reopen project after durable Scene/Timeline rebind.");
    GPlatform::Scene::Scene rebindRestartedScene;
    Require(GPlatform::Scene::SceneSerializer::Load(rebindRestartedScene, rebindScenePath),
        "Could not reload Scene asset reference after restart.");
    const auto* reloadedModel = rebindRestartedScene.world.GetComponent<GPlatform::Scene::ModelComponent>(rebindEntity);
    Require(reloadedModel && reloadedModel->assetReference.assetGuid == stableAssetId &&
        reloadedModel->assetReference.registryNamespace.IsValid(),
        "Scene serializer did not retain full AssetReference metadata.");
    const auto* reloadedMaterial = rebindRestartedScene.world.GetComponent<GPlatform::Scene::MaterialComponent>(rebindEntity);
    const auto* reloadedTexture = rebindRestartedScene.world.GetComponent<GPlatform::Scene::TextureComponent>(rebindEntity);
    const auto* reloadedAudio = rebindRestartedScene.world.GetComponent<GPlatform::Scene::AudioSourceComponent>(rebindEntity);
    Require(reloadedMaterial && reloadedMaterial->assetReference.registryNamespace.IsValid() &&
        reloadedTexture && reloadedTexture->assetReference.registryNamespace.IsValid() &&
        reloadedAudio && reloadedAudio->sources.size() == 1 &&
        reloadedAudio->sources.front().assetReference.registryNamespace.IsValid(),
        "Scene serializer did not retain Material, Texture and Audio AssetReference metadata.");
    Require(rebindRestartedTimeline.Snapshot().clips.size() == 1 &&
        rebindRestartedTimeline.Snapshot().clips.front().assetReference.assetGuid == stableAssetId,
        "Timeline serializer did not retain full AssetReference metadata.");

    Require(!ProjectDocument::UndoLastAssetRebind(rebindRestartedProject,
        rebindRestartedTimeline, rebindRestartedAssets, {&rebindRestartedScene},
        {root / L"Scenes" / L"Unrelated.gscene"}, timelinePath),
        "Durable Undo accepted a Scene file set that did not match the journal.");
    Require(ProjectDocument::UndoLastAssetRebind(rebindRestartedProject,
        rebindRestartedTimeline, rebindRestartedAssets, {&rebindRestartedScene},
        {rebindScenePath}, timelinePath),
        "Durable asset rebind Undo failed after application restart.");
    const auto* undoneModel = rebindRestartedScene.world.GetComponent<GPlatform::Scene::ModelComponent>(rebindEntity);
    Require(undoneModel && undoneModel->assetGuid == stableAssetId &&
        undoneModel->assetReference.assetGuid.empty(),
        "Post-restart Undo did not restore the original GUID-only Scene representation.");
    const auto* undoneMaterial = rebindRestartedScene.world.GetComponent<GPlatform::Scene::MaterialComponent>(rebindEntity);
    const auto* undoneTexture = rebindRestartedScene.world.GetComponent<GPlatform::Scene::TextureComponent>(rebindEntity);
    const auto* undoneAudio = rebindRestartedScene.world.GetComponent<GPlatform::Scene::AudioSourceComponent>(rebindEntity);
    Require(undoneMaterial && undoneMaterial->assetGuid == rebindMaterialRecord->id &&
        undoneMaterial->assetReference.assetGuid.empty() &&
        undoneTexture && undoneTexture->assetGuid == rebindTextureRecord->id &&
        undoneTexture->assetReference.assetGuid.empty() &&
        undoneAudio && undoneAudio->sources.size() == 1 &&
        undoneAudio->sources.front().assetGuid == rebindAudioRecord->id &&
        undoneAudio->sources.front().assetReference.assetGuid.empty(),
        "Post-restart Undo did not restore GUID-only Material, Texture and Audio references.");
    const auto undoneTimelineState = rebindRestartedTimeline.Snapshot();
    Require(undoneTimelineState.clips.size() == 1 &&
        undoneTimelineState.clips.front().assetId == "legacy-model-guid" &&
        undoneTimelineState.clips.front().assetReference.assetGuid == "legacy-model-guid",
        "Post-restart Undo did not restore the original Timeline reference.");

    // Project-wide discovery and mid-transaction failure injection. The callback
    // fails only after the second Scene has been written, forcing rollback of the
    // Timeline and both Scene files as well as the in-memory Timeline references.
    const auto discoveredRoot = root / L"AutoDiscoveryProject";
    const auto discoveredManifest = discoveredRoot / L"AutoDiscovery.gproj";
    ProjectManager discoveredProject;
    Require(discoveredProject.Create(discoveredManifest, L"Automatic Scene discovery"),
        "Could not create automatic Scene discovery project.");
    const auto discoveredAssetPath = discoveredRoot / L"Assets" / L"source.obj";
    std::filesystem::create_directories(discoveredAssetPath.parent_path(), error);
    Require(!error, "Could not create automatic discovery asset directory.");
    std::filesystem::copy_file(assetPath, discoveredAssetPath,
        std::filesystem::copy_options::overwrite_existing, error);
    Require(!error, "Could not copy stable asset into automatic discovery project.");
    AssetRegistry discoveredAssets;
    Require(discoveredAssets.Scan(discoveredRoot, L"Assets"),
        "Could not scan automatic discovery project assets.");
    const auto* discoveredAsset = discoveredAssets.FindByPath(std::filesystem::path(L"Assets/source.obj"));
    Require(discoveredAsset != nullptr, "Automatic discovery fixture asset was not indexed.");
    const auto discoveredAssetId = discoveredAsset->id;

    const auto discoveredScenesDirectory = discoveredRoot / L"Scenes";
    const auto discoveredTimelineDirectory = discoveredRoot / L"Timelines";
    std::filesystem::create_directories(discoveredScenesDirectory, error);
    Require(!error, "Could not create automatic discovery Scenes directory.");
    std::filesystem::create_directories(discoveredTimelineDirectory, error);
    Require(!error, "Could not create automatic discovery Timeline directory.");
    const auto discoveredSceneAPath = discoveredScenesDirectory / L"A.gscene";
    const auto discoveredSceneBPath = discoveredScenesDirectory / L"Nested" / L"B.gscene";
    std::filesystem::create_directories(discoveredSceneBPath.parent_path(), error);
    Require(!error, "Could not create nested automatic discovery Scene directory.");
    GPlatform::Scene::Scene discoveredSceneA;
    const auto discoveredEntityA = discoveredSceneA.world.CreateEntity("Discovered A");
    discoveredSceneA.world.AddComponent<GPlatform::Scene::ModelComponent>(discoveredEntityA,
        GPlatform::Scene::ModelComponent{discoveredAssetId});
    GPlatform::Scene::Scene discoveredSceneB;
    const auto discoveredEntityB = discoveredSceneB.world.CreateEntity("Discovered B");
    discoveredSceneB.world.AddComponent<GPlatform::Scene::ModelComponent>(discoveredEntityB,
        GPlatform::Scene::ModelComponent{discoveredAssetId});
    Require(GPlatform::Scene::SceneSerializer::Save(discoveredSceneA, discoveredSceneAPath) &&
        GPlatform::Scene::SceneSerializer::Save(discoveredSceneB, discoveredSceneBPath),
        "Could not persist automatic discovery Scene fixtures.");

    // Exceed the former 63-Scene limit: the transaction now contains 64 Scenes
    // plus one Timeline, and discovery must include the nested files as well.
    const auto bulkScenesDirectory = discoveredScenesDirectory / L"ZBatch";
    std::filesystem::create_directories(bulkScenesDirectory, error);
    Require(!error, "Could not create bulk Scene discovery directory.");
    std::vector<std::filesystem::path> bulkScenePaths;
    for (int sceneIndex = 0; sceneIndex < 62; ++sceneIndex)
    {
        GPlatform::Scene::Scene emptyScene;
        const auto bulkPath = bulkScenesDirectory /
            (L"Scene" + std::to_wstring(sceneIndex) + L".gscene");
        Require(GPlatform::Scene::SceneSerializer::Save(emptyScene, bulkPath),
            "Could not persist a bulk automatic-discovery Scene.");
        bulkScenePaths.push_back(bulkPath);
    }

    const auto discoveredTimelinePath = discoveredTimelineDirectory / L"Main.gtimeline";
    GPlatform::Timeline::TimelineEngine discoveredTimeline;
    Require(discoveredTimeline.SetDuration(10 * GPlatform::Timeline::TicksPerSecond),
        "Could not set automatic discovery Timeline duration.");
    const auto discoveredTrack = discoveredTimeline.AddTrack(
        GPlatform::Timeline::TrackType::Video, "Discovered media");
    Require(discoveredTrack.has_value(), "Could not create automatic discovery Timeline track.");
    const auto discoveredClip = discoveredTimeline.AddClip(*discoveredTrack,
        "legacy-discovered-guid", 0, 100, 0);
    Require(discoveredClip.has_value(), "Could not create automatic discovery Timeline clip.");
    AssetReference discoveredLegacyReference;
    discoveredLegacyReference.assetGuid = "legacy-discovered-guid";
    discoveredLegacyReference.expectedType = AssetType::Model;
    discoveredLegacyReference.lastKnownRelativePath = L"Assets/source.obj";
    discoveredLegacyReference.contentSha256 = stableAssetSha;
    Require(discoveredTimeline.SetClipAssetReference(*discoveredClip, discoveredLegacyReference) &&
        GPlatform::Timeline::TimelineSerializer::Save(discoveredTimeline, discoveredTimelinePath),
        "Could not persist automatic discovery Timeline fixture.");

    const auto readBytes = [](const std::filesystem::path& file)
    {
        std::ifstream input(file, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    };
    const auto beforeSceneA = readBytes(discoveredSceneAPath);
    const auto beforeSceneB = readBytes(discoveredSceneBPath);
    const auto beforeTimeline = readBytes(discoveredTimelinePath);
    std::vector<std::string> beforeBulkScenes;
    beforeBulkScenes.reserve(bulkScenePaths.size());
    for (const auto& bulkPath : bulkScenePaths) beforeBulkScenes.push_back(readBytes(bulkPath));
    std::size_t savedDocumentCallbacks = 0;
    const bool injectedRebind = ProjectDocument::RebindAllProjectAssetReferences(
        discoveredProject, discoveredTimeline, discoveredAssets, discoveredTimelinePath,
        false, [&](std::size_t documentIndex, const std::filesystem::path&)
        {
            ++savedDocumentCallbacks;
            return documentIndex != 2; // Fail after Timeline, Scene A and Scene B were written.
        });
    Require(!injectedRebind && savedDocumentCallbacks == 3,
        "Injected mid-transaction failure did not occur after the second Scene write.");
    Require(readBytes(discoveredSceneAPath) == beforeSceneA &&
        readBytes(discoveredSceneBPath) == beforeSceneB &&
        readBytes(discoveredTimelinePath) == beforeTimeline,
        "Mid-transaction rollback did not restore every Scene and Timeline file byte-for-byte.");
    for (std::size_t i = 0; i < bulkScenePaths.size(); ++i)
        Require(readBytes(bulkScenePaths[i]) == beforeBulkScenes[i],
            "Mid-transaction rollback changed a Scene beyond the former 63-Scene limit.");
    const auto rolledBackDiscoveredTimeline = discoveredTimeline.Snapshot();
    Require(rolledBackDiscoveredTimeline.clips.size() == 1 &&
        rolledBackDiscoveredTimeline.clips.front().assetId == "legacy-discovered-guid" &&
        rolledBackDiscoveredTimeline.clips.front().assetReference == discoveredLegacyReference,
        "Mid-transaction rollback did not restore the in-memory Timeline reference.");
    GPlatform::Scene::Scene rolledBackDiscoveredSceneA;
    GPlatform::Scene::Scene rolledBackDiscoveredSceneB;
    Require(GPlatform::Scene::SceneSerializer::Load(rolledBackDiscoveredSceneA, discoveredSceneAPath) &&
        GPlatform::Scene::SceneSerializer::Load(rolledBackDiscoveredSceneB, discoveredSceneBPath),
        "Could not reload Scene documents after injected rollback.");
    const auto* rolledBackModelA = rolledBackDiscoveredSceneA.world.GetComponent<GPlatform::Scene::ModelComponent>(discoveredEntityA);
    const auto* rolledBackModelB = rolledBackDiscoveredSceneB.world.GetComponent<GPlatform::Scene::ModelComponent>(discoveredEntityB);
    Require(rolledBackModelA && rolledBackModelA->assetGuid == discoveredAssetId &&
        rolledBackModelA->assetReference.assetGuid.empty() &&
        rolledBackModelB && rolledBackModelB->assetGuid == discoveredAssetId &&
        rolledBackModelB->assetReference.assetGuid.empty(),
        "Mid-transaction rollback did not restore the original Scene reference representation.");

    Require(ProjectDocument::RebindAllProjectAssetReferences(discoveredProject,
        discoveredTimeline, discoveredAssets, discoveredTimelinePath),
        "Automatic project-wide Scene discovery and rebind failed.");
    GPlatform::Scene::Scene reboundDiscoveredSceneA;
    GPlatform::Scene::Scene reboundDiscoveredSceneB;
    Require(GPlatform::Scene::SceneSerializer::Load(reboundDiscoveredSceneA, discoveredSceneAPath) &&
        GPlatform::Scene::SceneSerializer::Load(reboundDiscoveredSceneB, discoveredSceneBPath),
        "Could not reload automatically rebound Scene documents.");
    const auto* discoveredModelA = reboundDiscoveredSceneA.world.GetComponent<GPlatform::Scene::ModelComponent>(discoveredEntityA);
    const auto* discoveredModelB = reboundDiscoveredSceneB.world.GetComponent<GPlatform::Scene::ModelComponent>(discoveredEntityB);
    Require(discoveredModelA && discoveredModelA->assetReference.registryNamespace.IsValid() &&
        discoveredModelB && discoveredModelB->assetReference.registryNamespace.IsValid(),
        "Automatic discovery did not rebind every nested project Scene.");
    Require(ProjectDocument::UndoLastProjectAssetRebind(discoveredProject,
        discoveredTimeline, discoveredAssets, discoveredTimelinePath),
        "Automatic project-wide Scene discovery Undo failed.");
    GPlatform::Scene::Scene undoneDiscoveredSceneB;
    Require(GPlatform::Scene::SceneSerializer::Load(undoneDiscoveredSceneB, discoveredSceneBPath),
        "Could not reload Scene after automatic discovery Undo.");
    const auto* undoneDiscoveredModelB = undoneDiscoveredSceneB.world.GetComponent<GPlatform::Scene::ModelComponent>(discoveredEntityB);
    Require(undoneDiscoveredModelB && undoneDiscoveredModelB->assetGuid == discoveredAssetId &&
        undoneDiscoveredModelB->assetReference.assetGuid.empty() &&
        discoveredTimeline.Snapshot().clips.front().assetReference == discoveredLegacyReference,
        "Automatic discovery Undo did not restore Scene and Timeline references.");


    // Corrupt transaction metadata must fail closed without touching project data.
    const auto corruptJournalRoot = root / L"CorruptJournalIsolation";
    std::filesystem::create_directories(corruptJournalRoot, error);
    Require(!error, "Could not create isolated corrupt-journal project.");
    const auto corruptJournalPayload = corruptJournalRoot / L"payload.bin";
    {
        std::ofstream payload(corruptJournalPayload, std::ios::binary | std::ios::trunc);
        payload << "before-corruption";
        Require(static_cast<bool>(payload), "Could not create corrupt-journal payload.");
    }
    Require(ProjectFileTransactionStore::Begin(corruptJournalRoot, {L"payload.bin"}),
        "Could not begin corrupt-journal transaction.");
    {
        std::ofstream payload(corruptJournalPayload, std::ios::binary | std::ios::trunc);
        payload << "after-corruption";
        Require(static_cast<bool>(payload), "Could not write corrupt-journal post-image.");
    }
    Require(ProjectFileTransactionStore::Commit(corruptJournalRoot),
        "Could not commit corrupt-journal transaction.");
    {
        std::ofstream journal(corruptJournalRoot / L".gplatform" / L"transactions" /
            L"last" / L"journal.txt", std::ios::binary | std::ios::trunc);
        journal << "GPLATFORM_PROJECT_TXN damaged";
        Require(static_cast<bool>(journal), "Could not corrupt transaction journal fixture.");
    }
    Require(!ProjectFileTransactionStore::Recover(corruptJournalRoot),
        "Recovery accepted a structurally corrupted committed journal.");
    {
        std::ifstream payload(corruptJournalPayload, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(payload)),
            std::istreambuf_iterator<char>());
        Require(bytes == "after-corruption",
            "Failed recovery modified project data while its journal was corrupt.");
    }

    // Corrupt pre-image bytes must block Undo before the current committed file
    // is replaced. This checks backup integrity independently of journal parsing.
    const auto corruptBackupRoot = root / L"CorruptBackupIsolation";
    std::filesystem::create_directories(corruptBackupRoot, error);
    Require(!error, "Could not create isolated corrupt-backup project.");
    const auto corruptBackupPayload = corruptBackupRoot / L"payload.bin";
    {
        std::ofstream payload(corruptBackupPayload, std::ios::binary | std::ios::trunc);
        payload << "backup-before";
    }
    Require(ProjectFileTransactionStore::Begin(corruptBackupRoot, {L"payload.bin"}),
        "Could not begin corrupt-backup transaction.");
    {
        std::ofstream payload(corruptBackupPayload, std::ios::binary | std::ios::trunc);
        payload << "committed-after";
    }
    Require(ProjectFileTransactionStore::Commit(corruptBackupRoot),
        "Could not commit corrupt-backup transaction.");
    {
        std::ofstream backup(corruptBackupRoot / L".gplatform" / L"transactions" /
            L"last" / L"before" / L"0.bin", std::ios::binary | std::ios::trunc);
        backup << "tampered-preimage";
    }
    Require(!ProjectFileTransactionStore::UndoLast(corruptBackupRoot),
        "Undo accepted a corrupted pre-image backup.");
    {
        std::ifstream payload(corruptBackupPayload, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(payload)),
            std::istreambuf_iterator<char>());
        Require(bytes == "committed-after",
            "Rejected Undo changed the current committed document.");
    }

    // Two independent editor sessions saving the same project concurrently must
    // serialize at the document boundary and leave one complete, readable revision.
    const auto concurrentRoot = root / L"ConcurrentDocumentProject";
    const auto concurrentManifestPath = concurrentRoot / L"Concurrent.gproj";
    ProjectManager concurrentSetup;
    Require(concurrentSetup.Create(concurrentManifestPath, L"Concurrent document project"),
        "Could not create concurrent document project.");
    ProjectManager concurrentManagerA, concurrentManagerB;
    Require(concurrentManagerA.Open(concurrentManifestPath) &&
        concurrentManagerB.Open(concurrentManifestPath),
        "Could not open independent concurrent project sessions.");
    const auto concurrentTimelinePath = concurrentRoot / L"Timelines" / L"Main.gtimeline";
    GPlatform::Timeline::TimelineEngine concurrentTimelineA, concurrentTimelineB;
    Require(concurrentTimelineA.SetName("Concurrent revision A") &&
        concurrentTimelineB.SetName("Concurrent revision B"),
        "Could not prepare concurrent Timeline revisions.");
    AssetRegistry concurrentAssetsA, concurrentAssetsB;
    bool concurrentSaveA = false, concurrentSaveB = false;
    std::thread saveThreadA([&]
    {
        concurrentSaveA = ProjectDocument::Save(concurrentManagerA,
            concurrentTimelineA, concurrentAssetsA, concurrentTimelinePath);
    });
    std::thread saveThreadB([&]
    {
        concurrentSaveB = ProjectDocument::Save(concurrentManagerB,
            concurrentTimelineB, concurrentAssetsB, concurrentTimelinePath);
    });
    saveThreadA.join();
    saveThreadB.join();
    Require(concurrentSaveA && concurrentSaveB,
        "Concurrent ProjectDocument saves did not complete as serialized transactions.");
    GPlatform::Timeline::TimelineEngine concurrentReloadedTimeline;
    Require(GPlatform::Timeline::TimelineSerializer::Load(
        concurrentReloadedTimeline, concurrentTimelinePath),
        "Concurrent saves left an unreadable Timeline document.");
    const auto concurrentFinalName = concurrentReloadedTimeline.Snapshot().name;
    Require(concurrentFinalName == "Concurrent revision A" ||
        concurrentFinalName == "Concurrent revision B",
        "Concurrent saves left a torn or partially serialized Timeline revision.");


    // A committed file disappearing outside the transaction is a version conflict:
    // Undo must refuse to overwrite or recreate data when the post-image no longer
    // matches the committed generation.
    const auto lostCommittedRoot = root / L"LostCommittedFile";
    std::filesystem::create_directories(lostCommittedRoot, error);
    Require(!error, "Could not create lost-committed-file project.");
    const auto lostCommittedFile = lostCommittedRoot / L"document.bin";
    {
        std::ofstream file(lostCommittedFile, std::ios::binary | std::ios::trunc);
        file << "before-lost-file";
        Require(static_cast<bool>(file), "Could not create lost-file pre-image.");
    }
    Require(ProjectFileTransactionStore::Begin(lostCommittedRoot, {L"document.bin"}),
        "Could not begin lost-committed-file transaction.");
    {
        std::ofstream file(lostCommittedFile, std::ios::binary | std::ios::trunc);
        file << "committed-file-generation";
        Require(static_cast<bool>(file), "Could not write lost-file committed generation.");
    }
    Require(ProjectFileTransactionStore::Commit(lostCommittedRoot),
        "Could not commit lost-file transaction.");
    std::filesystem::remove(lostCommittedFile, error);
    Require(!error && !std::filesystem::exists(lostCommittedFile),
        "Could not simulate external loss of the committed file.");
    Require(!ProjectFileTransactionStore::UndoLast(lostCommittedRoot),
        "Undo recreated a committed file that disappeared outside the transaction.");
    Require(!std::filesystem::exists(lostCommittedFile),
        "Rejected Undo changed the externally missing file state.");

    // A file that existed at Begin but is lost before Commit is a legitimate
    // committed deletion. Undo must restore the exact captured pre-image.
    const auto deletedDuringSaveRoot = root / L"DeletedDuringSave";
    std::filesystem::create_directories(deletedDuringSaveRoot, error);
    Require(!error, "Could not create deleted-during-save project.");
    const auto deletedDuringSaveFile = deletedDuringSaveRoot / L"document.bin";
    {
        std::ofstream file(deletedDuringSaveFile, std::ios::binary | std::ios::trunc);
        file << "durable-original-generation";
        Require(static_cast<bool>(file), "Could not create deleted-during-save pre-image.");
    }
    Require(ProjectFileTransactionStore::Begin(deletedDuringSaveRoot, {L"document.bin"}),
        "Could not begin deleted-during-save transaction.");
    std::filesystem::remove(deletedDuringSaveFile, error);
    Require(!error && !std::filesystem::exists(deletedDuringSaveFile),
        "Could not simulate file loss during a transaction.");
    Require(ProjectFileTransactionStore::Commit(deletedDuringSaveRoot),
        "Could not commit transaction containing a deleted file.");
    Require(ProjectFileTransactionStore::UndoLast(deletedDuringSaveRoot),
        "Undo could not restore a file deleted during the committed transaction.");
    {
        std::ifstream file(deletedDuringSaveFile, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(file)),
            std::istreambuf_iterator<char>());
        Require(bytes == "durable-original-generation",
            "Undo did not restore the exact pre-transaction bytes of the lost file.");
    }

    // A post-commit writer advancing the file generation invalidates the undo
    // record. The conflicting writer's bytes must remain untouched.
    const auto versionConflictRoot = root / L"VersionConflict";
    std::filesystem::create_directories(versionConflictRoot, error);
    Require(!error, "Could not create version-conflict project.");
    const auto versionConflictFile = versionConflictRoot / L"document.bin";
    {
        std::ofstream file(versionConflictFile, std::ios::binary | std::ios::trunc);
        file << "generation-zero";
        Require(static_cast<bool>(file), "Could not create version-conflict pre-image.");
    }
    Require(ProjectFileTransactionStore::Begin(versionConflictRoot, {L"document.bin"}),
        "Could not begin version-conflict transaction.");
    {
        std::ofstream file(versionConflictFile, std::ios::binary | std::ios::trunc);
        file << "generation-one-committed";
        Require(static_cast<bool>(file), "Could not write committed version-conflict generation.");
    }
    Require(ProjectFileTransactionStore::Commit(versionConflictRoot),
        "Could not commit version-conflict transaction.");
    {
        std::ofstream file(versionConflictFile, std::ios::binary | std::ios::trunc);
        file << "generation-two-external-writer";
        Require(static_cast<bool>(file), "Could not write external conflicting generation.");
    }
    Require(!ProjectFileTransactionStore::UndoLast(versionConflictRoot),
        "Undo accepted a file generation that changed after commit.");
    {
        std::ifstream file(versionConflictFile, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(file)),
            std::istreambuf_iterator<char>());
        Require(bytes == "generation-two-external-writer",
            "Rejected version-conflict Undo overwrote the external writer's generation.");
    }

    // Recovery must fail closed when a PREPARED transaction has lost its
    // pre-image. It must not delete or partially rewrite the still-present target.
    const auto failedRecoveryRoot = root / L"MissingRecoveryPreimage";
    std::filesystem::create_directories(failedRecoveryRoot, error);
    Require(!error, "Could not create missing-recovery-preimage project.");
    const auto failedRecoveryFile = failedRecoveryRoot / L"document.bin";
    {
        std::ofstream file(failedRecoveryFile, std::ios::binary | std::ios::trunc);
        file << "recovery-before";
        Require(static_cast<bool>(file), "Could not create recovery pre-image.");
    }
    Require(ProjectFileTransactionStore::Begin(failedRecoveryRoot, {L"document.bin"}),
        "Could not begin missing-recovery-preimage transaction.");
    {
        std::ofstream file(failedRecoveryFile, std::ios::binary | std::ios::trunc);
        file << "interrupted-uncommitted-write";
        Require(static_cast<bool>(file), "Could not write interrupted recovery target.");
    }
    const auto missingPreimage = failedRecoveryRoot / L".gplatform" /
        L"transactions" / L"current" / L"before" / L"0.bin";
    std::filesystem::remove(missingPreimage, error);
    Require(!error && !std::filesystem::exists(missingPreimage),
        "Could not simulate loss of the transaction recovery pre-image.");
    Require(!ProjectFileTransactionStore::Recover(failedRecoveryRoot),
        "Recovery succeeded after its required pre-image was lost.");
    Require(ProjectFileTransactionStore::HasPending(failedRecoveryRoot),
        "Failed recovery discarded the pending journal needed for diagnosis or retry.");
    {
        std::ifstream file(failedRecoveryFile, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(file)),
            std::istreambuf_iterator<char>());
        Require(bytes == "interrupted-uncommitted-write",
            "Failed recovery modified the target despite a missing pre-image.");
    }

    std::filesystem::remove_all(root, error);
    return 0;
}
