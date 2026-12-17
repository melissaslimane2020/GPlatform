#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace GPlatform::Project
{
    // Durable transaction boundary for the project files coordinated by ProjectDocument.
    // A PREPARED journal is rolled back during the next project open; a COMMITTED journal
    // is retained as the most recent undo record.
    class ProjectFileTransactionStore final
    {
    public:
        [[nodiscard]] static bool Begin(const std::filesystem::path& projectRoot,
            const std::vector<std::filesystem::path>& relativeFiles,
            const std::string& registryProjectId = {},
            std::uint64_t registryGeneration = 0) noexcept;
        [[nodiscard]] static bool Commit(const std::filesystem::path& projectRoot) noexcept;
        [[nodiscard]] static bool Recover(const std::filesystem::path& projectRoot) noexcept;
        [[nodiscard]] static bool UndoLast(const std::filesystem::path& projectRoot) noexcept;
        [[nodiscard]] static bool UndoLast(const std::filesystem::path& projectRoot,
            const std::vector<std::filesystem::path>& expectedRelativeFiles) noexcept;
        [[nodiscard]] static bool HasPending(const std::filesystem::path& projectRoot) noexcept;
    };
}
