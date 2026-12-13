#include "GPlatform/Project/ProjectManager.hpp"
#include "GPlatform/Project/ProjectManifest.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>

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

    ProjectManager reopened;
    Require(reopened.Open(manifestPath), "Saved project could not be reopened.");
    const auto* restored = reopened.GetManifest();
    Require(restored != nullptr && restored->name == L"مشروع مونتاج",
        "Project identity was not restored.");
    Require(restored->startTimeline == L"Timelines/Cut.gtimeline",
        "Active Timeline reference was not restored.");

    std::filesystem::remove_all(root, error);
    return 0;
}
