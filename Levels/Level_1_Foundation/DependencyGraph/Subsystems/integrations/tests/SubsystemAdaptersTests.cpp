#include "CookerSubsystemAdapter.hpp"
#include "PlayerSubsystemAdapter.hpp"
#include "RuntimeSubsystemAdapter.hpp"

#include <cassert>
#include <filesystem>
#include <memory>

int main()
{
    using namespace GPlatform;
    using namespace GPlatform::Subsystems;
    using namespace GPlatform::Subsystems::Integrations;

    {
        SubsystemRegistry registry;
        auto host = std::make_shared<Player::PlayerHost>();
        PlayerSubsystemOptions options;
        options.instance = nullptr;
        options.contentPath = std::filesystem::path{"invalid-project.gscene"};
        assert(PlayerSubsystemAdapter::Register(registry, host, options));
        LifecycleOrchestrator lifecycle{registry};
        const auto initialized = lifecycle.Initialize("windows");
        assert(!initialized);
        assert(!host->IsInitialized());
        assert(host->Window() == nullptr);
        assert(!host->LastError().empty());
    }

    {
        SubsystemRegistry registry;
        auto runtime = std::make_shared<Runtime::GameRuntime>();
        auto input = std::make_shared<Input::InputSystem>();
        RuntimeSubsystemOptions options;
        options.contentPath = std::filesystem::path{"missing-runtime-scene.gscene"};
        assert(RuntimeSubsystemAdapter::Register(registry, runtime, input, options));
        LifecycleOrchestrator lifecycle{registry};
        const auto initialized = lifecycle.Initialize("windows");
        assert(!initialized);
        assert(runtime->GetState() == Runtime::GameRuntimeState::Uninitialized);
    }

    {
        SubsystemRegistry registry;
        CookerJobOptions options;
        options.manifestPath = std::filesystem::temp_directory_path() / "gplatform-missing-project.gproj";
        options.packagePath = std::filesystem::temp_directory_path() / "gplatform-test-output.gpack";
        auto job = std::make_shared<CookerJob>(options);
        assert(CookerSubsystemAdapter::Register(registry, job));
        LifecycleOrchestrator lifecycle{registry};
        const auto initialized = lifecycle.Initialize("windows");
        assert(!initialized);
        const auto snapshot = job->Snapshot();
        assert(snapshot.state == CookerJobState::Failed);
        assert(!snapshot.error.empty());
    }

    return 0;
}
