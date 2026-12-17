#include "GPlatform/Player/PlayerHost.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"
#include "PlayerSubsystemAdapter.hpp"
#include "RuntimeSubsystemAdapter.hpp"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

int main()
{
    using namespace GPlatform;

    const auto scenePath = std::filesystem::temp_directory_path() /
        (L"GPlatformPlayerHostLifecycle-" + std::to_wstring(GetCurrentProcessId()) + L".gscene");

    {
        auto runtime = std::make_shared<Runtime::GameRuntime>();
        auto input = std::make_shared<Input::InputSystem>();
        Player::PlayerHost host(runtime, input);
        assert(!host.IsInitialized());
        assert(!host.IsRunning());
        assert(host.Window() == nullptr);
        assert(runtime->GetState() == Runtime::GameRuntimeState::Uninitialized);

        // Invalid native startup must fail before acquiring COM, HWND or D3D resources.
        assert(!host.Initialize(nullptr, SW_HIDE));
        assert(!host.IsInitialized());
        assert(!host.IsRunning());
        assert(host.Window() == nullptr);
        assert(runtime->GetState() == Runtime::GameRuntimeState::Uninitialized);
        assert(!host.Start());
        assert(host.Run() == EXIT_FAILURE);
        assert(!host.PumpFrame(1.0 / 60.0));
        assert(!host.PumpFrame(-1.0));
        host.Stop();
        host.RequestStop();
        host.Shutdown();
        host.Shutdown();
    }

    Scene::Scene scene;
    assert(Scene::SceneSerializer::Save(scene, scenePath));

    {
        using namespace Subsystems;
        using namespace Subsystems::Integrations;

        auto runtime = std::make_shared<Runtime::GameRuntime>();
        auto input = std::make_shared<Input::InputSystem>();
        auto player = std::make_shared<Player::PlayerHost>(runtime, input);
        SubsystemRegistry registry;

        RuntimeSubsystemOptions runtimeOptions;
        runtimeOptions.contentPath = scenePath;
        assert(RuntimeSubsystemAdapter::Register(registry, runtime, input, runtimeOptions));

        PlayerSubsystemOptions playerOptions;
        playerOptions.instance = GetModuleHandleW(nullptr);
        playerOptions.runtime = runtime;
        playerOptions.input = input;
        playerOptions.runtimeSubsystemId = runtimeOptions.id;
        assert(PlayerSubsystemAdapter::Register(registry, player, playerOptions));

        LifecycleOrchestrator lifecycle{registry};
        if (!lifecycle.Initialize("windows"))
        {
            const auto error = player->LastError();
            (void)lifecycle.Shutdown();
            std::error_code cleanupError;
            std::filesystem::remove(scenePath, cleanupError);
            // D3D11 device creation is environment-dependent (e.g. headless CI).
            if (error == L"D3D11 runtime renderer initialization failed.")
                return 77;
            return EXIT_FAILURE;
        }

        assert(runtime->GetState() == Runtime::GameRuntimeState::SceneLoaded);
        assert(player->IsInitialized());
        assert(player->Window() != nullptr);
        assert(player->Renderer().IsReady());

        assert(lifecycle.Start());
        assert(runtime->GetState() == Runtime::GameRuntimeState::Playing);
        assert(player->IsRunning());
        assert(PlayerSubsystemAdapter::PumpFrame(*player, 1.0 / 60.0));

        assert(lifecycle.Stop());
        assert(!player->IsRunning());
        assert(runtime->GetState() == Runtime::GameRuntimeState::SceneLoaded);
        assert(lifecycle.Shutdown());
        assert(!player->IsInitialized());
        assert(player->Window() == nullptr);
        assert(!player->Renderer().IsReady());
        assert(runtime->GetState() == Runtime::GameRuntimeState::Uninitialized);
    }

    std::error_code cleanupError;
    std::filesystem::remove(scenePath, cleanupError);
    return EXIT_SUCCESS;
}
