#include "GPlatform/Project/AssetImport/ImportSession.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace GPlatform::Project::AssetImport
{
    ImportSession::ImportSession(Core::JobSystem& jobs)
        : m_group(jobs), m_state(std::make_shared<SharedState>())
    {
    }

    ImportSession::~ImportSession()
    {
        (void)Cancel();
        try { Wait(); } catch (...) {}
    }

    bool ImportSession::Start(Operation operation, const Core::JobPriority priority)
    {
        if (!operation) return false;
        {
            std::scoped_lock lock(m_state->mutex);
            if (m_state->progress.state != ImportSessionState::Created) return false;
            m_state->progress.state = ImportSessionState::Running;
            m_state->progress.stage = "Queued";
        }

        const auto state = m_state;
        try
        {
            m_completion = m_group.Submit(
                [state, operation = std::move(operation)](const std::stop_token token) mutable
                {
                    const ProgressReporter report = [state](const std::uint64_t completed,
                        const std::uint64_t total, std::string stage)
                    {
                        std::scoped_lock lock(state->mutex);
                        state->progress.completedUnits = total == 0 ? completed :
                            (std::min)(completed, total);
                        state->progress.totalUnits = total;
                        state->progress.stage = std::move(stage);
                    };

                    ImportResult<std::shared_ptr<MeshAsset>> result;
                    try
                    {
                        if (token.stop_requested())
                        {
                            result.AddDiagnostic({DiagnosticSeverity::Warning, ImportStage::Preflight,
                                ImportError::ImportFailed, {}, "Import was cancelled before execution.", 0, 0});
                        }
                        else
                        {
                            report(0, 0, "Importing");
                            result = operation(token, report);
                            if (token.stop_requested() && result.Succeeded())
                            {
                                result.value.reset();
                                result.AddDiagnostic({DiagnosticSeverity::Warning, ImportStage::Publish,
                                    ImportError::ImportFailed, {}, "Import result discarded because cancellation was requested.", 0, 0});
                            }
                        }
                    }
                    catch (const std::exception& error)
                    {
                        result.AddDiagnostic({DiagnosticSeverity::Error, ImportStage::Parse,
                            ImportError::ImportFailed, {}, error.what(), 0, 0});
                    }
                    catch (...)
                    {
                        result.AddDiagnostic({DiagnosticSeverity::Error, ImportStage::Parse,
                            ImportError::ImportFailed, {}, "Importer raised an unknown exception.", 0, 0});
                    }

                    std::scoped_lock lock(state->mutex);
                    state->result = std::move(result);
                    if (token.stop_requested())
                        state->progress.state = ImportSessionState::Cancelled;
                    else
                        state->progress.state = state->result.Succeeded()
                            ? ImportSessionState::Succeeded : ImportSessionState::Failed;
                    state->progress.stage = state->progress.state == ImportSessionState::Succeeded
                        ? "Completed" : state->progress.state == ImportSessionState::Cancelled
                        ? "Cancelled" : "Failed";
                    if (state->progress.totalUnits != 0)
                        state->progress.completedUnits = state->progress.state == ImportSessionState::Succeeded
                            ? state->progress.totalUnits : state->progress.completedUnits;
                }, priority);
        }
        catch (...)
        {
            std::scoped_lock lock(m_state->mutex);
            m_state->progress.state = ImportSessionState::Failed;
            m_state->progress.stage = "SubmissionFailed";
            m_state->result.AddDiagnostic({DiagnosticSeverity::Error, ImportStage::Preflight,
                ImportError::ImportFailed, {}, "JobSystem rejected the import task.", 0, 0});
            return false;
        }
        return true;
    }

    bool ImportSession::Cancel() noexcept
    {
        const bool requested = m_group.Cancel();
        std::scoped_lock lock(m_state->mutex);
        if (m_state->progress.state == ImportSessionState::Created)
        {
            m_state->progress.state = ImportSessionState::Cancelled;
            m_state->progress.stage = "Cancelled";
        }
        return requested;
    }

    void ImportSession::Wait()
    {
        m_group.Wait();
        if (m_completion.valid()) m_completion.get();
    }


    bool ImportSession::StartCIR(CIROperation operation, const Core::JobPriority priority)
    {
        if (!operation) return false;
        {
            std::scoped_lock lock(m_state->mutex);
            if (m_state->progress.state != ImportSessionState::Created) return false;
            m_state->progress.state = ImportSessionState::Running;
            m_state->progress.stage = "Queued CIR";
        }
        const auto state = m_state;
        try
        {
            m_completion = m_group.Submit(
                [state, operation = std::move(operation)](const std::stop_token token) mutable
                {
                    const ProgressReporter report = [state](const std::uint64_t completed,
                        const std::uint64_t total, std::string stage)
                    {
                        std::scoped_lock lock(state->mutex);
                        state->progress.completedUnits = total == 0 ? completed : (std::min)(completed, total);
                        state->progress.totalUnits = total;
                        state->progress.stage = std::move(stage);
                    };
                    ImportResult<CIRDocument> result;
                    try
                    {
                        if (token.stop_requested())
                            result.AddDiagnostic({DiagnosticSeverity::Warning, ImportStage::Preflight,
                                ImportError::ImportFailed, {}, "CIR import cancelled before execution.", 0, 0});
                        else
                        {
                            report(0, 0, "Importing CIR");
                            result = operation(token, report);
                            if (token.stop_requested() && result.Succeeded())
                            {
                                result.value.reset();
                                result.AddDiagnostic({DiagnosticSeverity::Warning, ImportStage::Publish,
                                    ImportError::ImportFailed, {}, "CIR result discarded after cancellation.", 0, 0});
                            }
                        }
                    }
                    catch (const std::exception& error)
                    {
                        result.AddDiagnostic({DiagnosticSeverity::Error, ImportStage::Parse,
                            ImportError::ImportFailed, {}, error.what(), 0, 0});
                    }
                    catch (...)
                    {
                        result.AddDiagnostic({DiagnosticSeverity::Error, ImportStage::Parse,
                            ImportError::ImportFailed, {}, "CIR importer raised an unknown exception.", 0, 0});
                    }
                    std::scoped_lock lock(state->mutex);
                    state->cirResult = std::move(result);
                    if (token.stop_requested()) state->progress.state = ImportSessionState::Cancelled;
                    else state->progress.state = state->cirResult.Succeeded()
                        ? ImportSessionState::Succeeded : ImportSessionState::Failed;
                    state->progress.stage = state->progress.state == ImportSessionState::Succeeded
                        ? "CIR completed" : state->progress.state == ImportSessionState::Cancelled
                        ? "CIR cancelled" : "CIR failed";
                    if (state->progress.totalUnits != 0 && state->progress.state == ImportSessionState::Succeeded)
                        state->progress.completedUnits = state->progress.totalUnits;
                }, priority);
        }
        catch (...)
        {
            std::scoped_lock lock(m_state->mutex);
            m_state->progress.state = ImportSessionState::Failed;
            m_state->progress.stage = "CIR submission failed";
            m_state->cirResult.AddDiagnostic({DiagnosticSeverity::Error, ImportStage::Preflight,
                ImportError::ImportFailed, {}, "JobSystem rejected the CIR task.", 0, 0});
            return false;
        }
        return true;
    }

    ImportProgress ImportSession::Progress() const
    {
        std::scoped_lock lock(m_state->mutex);
        return m_state->progress;
    }

    ImportResult<std::shared_ptr<MeshAsset>> ImportSession::Result() const
    {
        std::scoped_lock lock(m_state->mutex);
        return m_state->result;
    }

    ImportResult<CIRDocument> ImportSession::CIRResult() const
    {
        std::scoped_lock lock(m_state->mutex);
        return m_state->cirResult;
    }
}
