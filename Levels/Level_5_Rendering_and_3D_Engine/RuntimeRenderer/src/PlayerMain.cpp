#include "GPlatform/Subsystems/Subsystems.hpp"
#include "PlayerSubsystemAdapter.hpp"

#include <shellapi.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <utility>

namespace
{
    constexpr wchar_t PlayerTitle[] = L"GPlatform Player";

    void ShowPlayerError(const std::shared_ptr<GPlatform::Player::PlayerHost>& player)
    {
        const std::wstring message = player && !player->LastError().empty()
            ? player->LastError()
            : L"The player could not be initialized.";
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

    auto player = std::make_shared<Player::PlayerHost>();
    SubsystemRegistry registry;
    PlayerSubsystemOptions options;
    options.instance = instance;
    options.showCommand = showCommand;
    options.contentPath = contentPath;

    if (!PlayerSubsystemAdapter::Register(registry, player, std::move(options)))
    {
        ShowPlayerError(player);
        return EXIT_FAILURE;
    }

    LifecycleOrchestrator lifecycle{registry};
    if (!lifecycle.Initialize("windows"))
    {
        ShowPlayerError(player);
        player->Shutdown();
        return EXIT_FAILURE;
    }
    if (!lifecycle.Start())
    {
        ShowPlayerError(player);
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

    if (frameFailed) ShowPlayerError(player);
    (void)lifecycle.Stop();
    (void)lifecycle.Shutdown();
    return frameFailed ? EXIT_FAILURE : EXIT_SUCCESS;
}
