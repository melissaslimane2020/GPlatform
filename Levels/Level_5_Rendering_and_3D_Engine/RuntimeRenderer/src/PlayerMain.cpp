#include "GPlatform/Player/PlayerHost.hpp"

#include <shellapi.h>

#include <cstdlib>
#include <filesystem>

namespace
{
    constexpr wchar_t PlayerTitle[] = L"GPlatform Player";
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

    GPlatform::Player::PlayerHost player;
    if (!player.Initialize(instance, showCommand, contentPath) || !player.Start())
    {
        const std::wstring message = player.LastError().empty()
            ? L"The player could not be initialized."
            : player.LastError();
        MessageBoxW(nullptr, message.c_str(), PlayerTitle, MB_OK | MB_ICONERROR);
        player.Shutdown();
        return EXIT_FAILURE;
    }

    const int result = player.Run();
    if (result != EXIT_SUCCESS && !player.LastError().empty())
        MessageBoxW(player.Window(), player.LastError().c_str(), PlayerTitle, MB_OK | MB_ICONERROR);
    player.Shutdown();
    return result;
}
