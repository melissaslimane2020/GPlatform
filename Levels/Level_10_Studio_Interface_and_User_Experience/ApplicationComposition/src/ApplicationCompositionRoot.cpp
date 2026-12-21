#include "GPlatform/Editor/ApplicationCompositionRoot.hpp"

#include <exception>
#include <utility>

namespace GPlatform::Editor
{
    bool ApplicationCompositionRoot::AddStage(std::string name,
        InitializeStage initialize, ShutdownStage shutdown)
    {
        if ((state_ != State::Configuring && state_ != State::Stopped) ||
            name.empty() || !initialize || !shutdown)
            return false;

        for (const auto& stage : stages_)
            if (stage.name == name) return false;

        stages_.push_back(Stage{std::move(name), std::move(initialize), std::move(shutdown)});
        return true;
    }

    bool ApplicationCompositionRoot::Initialize() noexcept
    {
        if (state_ != State::Configuring && state_ != State::Stopped)
            return false;

        state_ = State::Initializing;
        lastError_.clear();
        initializedStageCount_ = 0;

        for (const auto& stage : stages_)
        {
            bool initialized = false;
            try
            {
                initialized = stage.initialize();
            }
            catch (const std::exception& exception)
            {
                lastError_ = stage.name + ": " + exception.what();
            }
            catch (...)
            {
                lastError_ = stage.name + ": initialization raised an unknown exception.";
            }

            if (!initialized)
            {
                if (lastError_.empty())
                    lastError_ = stage.name + ": initialization returned false.";
                Rollback();
                state_ = State::Failed;
                return false;
            }

            ++initializedStageCount_;
        }

        state_ = State::Running;
        return true;
    }

    void ApplicationCompositionRoot::Shutdown() noexcept
    {
        if (state_ == State::Configuring || state_ == State::Stopped)
            return;

        state_ = State::ShuttingDown;
        Rollback();
        state_ = State::Stopped;
    }

    void ApplicationCompositionRoot::Rollback() noexcept
    {
        while (initializedStageCount_ != 0)
        {
            --initializedStageCount_;
            try
            {
                stages_[initializedStageCount_].shutdown();
            }
            catch (...)
            {
                // Continue unwinding remaining owners. Shutdown callbacks are
                // required to be best-effort and non-throwing at the boundary.
            }
        }
    }
}
