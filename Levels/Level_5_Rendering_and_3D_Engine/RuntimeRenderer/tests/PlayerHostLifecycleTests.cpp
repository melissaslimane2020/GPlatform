#include "GPlatform/Player/PlayerHost.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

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
        auto runtime = std::make_shared<Runtime::GameRuntime>();
        auto input = std::make_shared<Input::InputSystem>();
        assert(runtime->Initialize({}, Core::ConfigurationProfile::Player));
        assert(runtime->LoadScene(scenePath));

        Player::PlayerHost host(runtime, input);
        if (!host.Initialize(GetModuleHandleW(nullptr), SW_HIDE))
        {
            const auto error = host.LastError();
            host.Shutdown();
            runtime->Shutdown();
            std::error_code cleanupError;
            std::filesystem::remove(scenePath, cleanupError);
            // D3D11 device creation is environment-dependent (e.g. headless CI).
            if (error == L"D3D11 runtime renderer initialization failed.")
                return 77;
            return EXIT_FAILURE;
        }

        assert(host.IsInitialized());
        assert(host.Window() != nullptr);
        assert(host.Renderer().IsReady());
        assert(runtime->GetState() == Runtime::GameRuntimeState::SceneLoaded);

        assert(runtime->Start(*input));
        assert(host.Start());
        assert(host.IsRunning());
        assert(runtime->GetState() == Runtime::GameRuntimeState::Playing);
        assert(host.PumpFrame(1.0 / 60.0));

        host.Stop();
        assert(!host.IsRunning());
        assert(runtime->GetState() == Runtime::GameRuntimeState::Playing);
        host.Shutdown();
        assert(!host.IsInitialized());
        assert(host.Window() == nullptr);
        assert(!host.Renderer().IsReady());
        runtime->Stop();
        assert(runtime->GetState() == Runtime::GameRuntimeState::SceneLoaded);
        runtime->Shutdown();
        assert(runtime->GetState() == Runtime::GameRuntimeState::Uninitialized);
    }

    std::error_code cleanupError;
    std::filesystem::remove(scenePath, cleanupError);
    return EXIT_SUCCESS;
}
