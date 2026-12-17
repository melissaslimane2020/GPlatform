#include "GPlatform/Player/PlayerHost.hpp"
#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/SceneSerializer.hpp"

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <string>

int main()
{
    using GPlatform::Player::PlayerHost;

    const auto scenePath = std::filesystem::temp_directory_path() /
        (L"GPlatformPlayerHostLifecycle-" + std::to_wstring(GetCurrentProcessId()) + L".gscene");

    {
        PlayerHost host;
        assert(!host.IsInitialized());
        assert(!host.IsRunning());
        assert(host.Window() == nullptr);
        assert(host.Runtime().GetState() == GPlatform::Runtime::GameRuntimeState::Uninitialized);

        // Invalid input must fail before COM, Runtime, HWND or D3D resources are acquired.
        assert(!host.Initialize(nullptr, SW_HIDE, scenePath));
        assert(!host.IsInitialized());
        assert(!host.IsRunning());
        assert(host.Window() == nullptr);
        assert(host.Runtime().GetState() == GPlatform::Runtime::GameRuntimeState::Uninitialized);
        assert(!host.Start());
        assert(host.Run() == EXIT_FAILURE);
        assert(!host.PumpFrame(1.0 / 60.0));
        assert(!host.PumpFrame(-1.0));
        host.Stop();
        host.RequestStop();
        host.Shutdown();
        host.Shutdown();
    }

    GPlatform::Scene::Scene scene;
    assert(GPlatform::Scene::SceneSerializer::Save(scene, scenePath));

    {
        PlayerHost host;
        if (!host.Initialize(GetModuleHandleW(nullptr), SW_HIDE, scenePath))
        {
            const auto error = host.LastError();
            host.Shutdown();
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
        assert(host.Runtime().GetState() == GPlatform::Runtime::GameRuntimeState::SceneLoaded);

        assert(host.Start());
        assert(host.IsRunning());
        assert(host.Runtime().GetState() == GPlatform::Runtime::GameRuntimeState::Playing);
        assert(host.PumpFrame(1.0 / 60.0));

        host.Stop();
        assert(!host.IsRunning());
        assert(host.Runtime().GetState() == GPlatform::Runtime::GameRuntimeState::SceneLoaded);
        host.Shutdown();
        assert(!host.IsInitialized());
        assert(host.Window() == nullptr);
        assert(!host.Renderer().IsReady());
        assert(host.Runtime().GetState() == GPlatform::Runtime::GameRuntimeState::Uninitialized);
    }

    std::error_code cleanupError;
    std::filesystem::remove(scenePath, cleanupError);
    return EXIT_SUCCESS;
}
