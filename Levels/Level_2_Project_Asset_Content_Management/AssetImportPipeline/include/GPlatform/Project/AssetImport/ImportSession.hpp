#pragma once

#include "GPlatform/Core/JobGroup.hpp"
#include "GPlatform/Project/AssetImport/CIR.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"

#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>

namespace GPlatform::Project::AssetImport
{
    enum class ImportSessionState : std::uint8_t { Created, Running, Succeeded, Failed, Cancelled };

    struct ImportProgress
    {
        std::uint64_t completedUnits = 0;
        std::uint64_t totalUnits = 0;
        std::string stage;
        ImportSessionState state = ImportSessionState::Created;
        [[nodiscard]] double Fraction() const noexcept
        {
            return totalUnits == 0 ? 0.0 :
                static_cast<double>(completedUnits) / static_cast<double>(totalUnits);
        }
    };

    class ImportSession final
    {
    public:
        using ProgressReporter = std::function<void(std::uint64_t, std::uint64_t, std::string)>;
        using Operation = std::function<ImportResult<std::shared_ptr<MeshAsset>>(
            std::stop_token, const ProgressReporter&)>;
        using CIROperation = std::function<ImportResult<CIRDocument>(
            std::stop_token, const ProgressReporter&)>;

        explicit ImportSession(Core::JobSystem& jobs);
        ImportSession(const ImportSession&) = delete;
        ImportSession& operator=(const ImportSession&) = delete;
        ~ImportSession();

        [[nodiscard]] bool Start(Operation operation, Core::JobPriority priority = Core::JobPriority::Normal);
        // CIR jobs share the same JobGroup, progress, cancellation and lifetime contract.
        [[nodiscard]] bool StartCIR(CIROperation operation, Core::JobPriority priority = Core::JobPriority::Normal);
        [[nodiscard]] bool Cancel() noexcept;
        void Wait();
        [[nodiscard]] ImportProgress Progress() const;
        [[nodiscard]] ImportResult<std::shared_ptr<MeshAsset>> Result() const;
        [[nodiscard]] ImportResult<CIRDocument> CIRResult() const;

    private:
        struct SharedState
        {
            mutable std::mutex mutex;
            ImportProgress progress;
            ImportResult<std::shared_ptr<MeshAsset>> result;
            ImportResult<CIRDocument> cirResult;
        };

        Core::JobGroup m_group;
        std::shared_ptr<SharedState> m_state;
        std::future<void> m_completion;
    };
}
