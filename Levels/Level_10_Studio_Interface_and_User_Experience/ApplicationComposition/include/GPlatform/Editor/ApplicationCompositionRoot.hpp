#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace GPlatform::Editor
{
    // Level 10 owns application composition and coordinates lifecycle only.
    // Concrete engine, project, scene, rendering and editor systems remain owned
    // by their respective levels and are supplied as stage callbacks by the host.
    class ApplicationCompositionRoot final
    {
    public:
        using InitializeStage = std::function<bool()>;
        using ShutdownStage = std::function<void()>;

        enum class State
        {
            Configuring,
            Initializing,
            Running,
            ShuttingDown,
            Stopped,
            Failed
        };

        ApplicationCompositionRoot() = default;
        ApplicationCompositionRoot(const ApplicationCompositionRoot&) = delete;
        ApplicationCompositionRoot& operator=(const ApplicationCompositionRoot&) = delete;

        [[nodiscard]] bool AddStage(std::string name,
            InitializeStage initialize, ShutdownStage shutdown);

        // Initializes stages in registration order. If a stage fails or throws,
        // all previously initialized stages are shut down in reverse order.
        [[nodiscard]] bool Initialize() noexcept;

        // Idempotent, reverse-order shutdown. The root can be initialized again
        // after a completed shutdown, which supports application session restart.
        void Shutdown() noexcept;

        [[nodiscard]] State GetState() const noexcept { return state_; }
        [[nodiscard]] std::size_t GetInitializedStageCount() const noexcept
        {
            return initializedStageCount_;
        }
        [[nodiscard]] const std::string& GetLastError() const noexcept
        {
            return lastError_;
        }

    private:
        struct Stage
        {
            std::string name;
            InitializeStage initialize;
            ShutdownStage shutdown;
        };

        void Rollback() noexcept;

        std::vector<Stage> stages_;
        std::size_t initializedStageCount_{0};
        State state_{State::Configuring};
        std::string lastError_;
    };
}
