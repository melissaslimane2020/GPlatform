#include "GPlatform/Subsystems/Subsystems.hpp"
#include "PlayerSubsystemAdapter.hpp"
#include "RuntimeSubsystemAdapter.hpp"

#include <shellapi.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <utility>

namespace
{
    constexpr wchar_t PlayerTitle[] = L"GPlatform Player";

    void ShowPlayerError(
        const std::shared_ptr<GPlatform::Player::PlayerHost>& player,
        const std::shared_ptr<GPlatform::Runtime::GameRuntime>& runtime)
    {
        std::wstring message = L"The player could not be initialized.";
        if (player && !player->LastError().empty())
            message = player->LastError();
        else if (runtime && !runtime->GetLastError().empty())
            message.assign(runtime->GetLastError().begin(), runtime->GetLastError().end());
        MessageBoxW(player ? player->Window() : nullptr, message.c_str(), PlayerTitle, MB_OK | MB_ICONERROR);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
    int argumentCount = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    if (!arguments || argumentCount < 2)
    {
        MessageBoxW(nullptr,
            L"Usage: GPlatformPlayer.exe <project.gpack | project.gproj | scene.gscene>",
            PlayerTitle, MB_OK | MB_ICONINFORMATION);
        if (arguments) LocalFree(arguments);
        return EXIT_FAILURE;
    }

    const std::filesystem::path contentPath(arguments[1]);
    LocalFree(arguments);

    using namespace GPlatform;
    using namespace GPlatform::Subsystems;
    using namespace GPlatform::Subsystems::Integrations;

    auto runtime = std::make_shared<Runtime::GameRuntime>();
    auto input = std::make_shared<Input::InputSystem>();
    auto player = std::make_shared<Player::PlayerHost>(runtime, input);
    SubsystemRegistry registry;

    RuntimeSubsystemOptions runtimeOptions;
    runtimeOptions.contentPath = contentPath;
    if (!RuntimeSubsystemAdapter::Register(registry, runtime, input, runtimeOptions))
    {
        ShowPlayerError(player, runtime);
        return EXIT_FAILURE;
    }

    PlayerSubsystemOptions playerOptions;
    playerOptions.instance = instance;
    playerOptions.showCommand = showCommand;
    playerOptions.runtime = runtime;
    playerOptions.input = input;
    playerOptions.runtimeSubsystemId = runtimeOptions.id;
    if (!PlayerSubsystemAdapter::Register(registry, player, std::move(playerOptions)))
    {
        ShowPlayerError(player, runtime);
        return EXIT_FAILURE;
    }

    LifecycleOrchestrator lifecycle{registry};
    if (!lifecycle.Initialize("windows"))
    {
        ShowPlayerError(player, runtime);
        (void)lifecycle.Shutdown();
        return EXIT_FAILURE;
    }
    if (!lifecycle.Start())
    {
        ShowPlayerError(player, runtime);
        (void)lifecycle.Shutdown();
        return EXIT_FAILURE;
    }

    auto previousFrame = std::chrono::steady_clock::now();
    bool frameFailed = false;
    while (player->IsRunning())
    {
        const auto now = std::chrono::steady_clock::now();
        const double delta = std::chrono::duration<double>(now - previousFrame).count();
        previousFrame = now;

        const auto frame = PlayerSubsystemAdapter::PumpFrame(*player, delta);
        if (!frame)
        {
            frameFailed = !player->LastError().empty();
            break;
        }
        if (player->IsRunning()) Sleep(1);
    }

    if (frameFailed) ShowPlayerError(player, runtime);
    (void)lifecycle.Stop();
    (void)lifecycle.Shutdown();
    return frameFailed ? EXIT_FAILURE : EXIT_SUCCESS;
}
