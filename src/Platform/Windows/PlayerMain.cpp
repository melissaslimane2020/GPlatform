#include "GPlatform/Input/InputSystem.hpp"
#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/ProjectExportService.hpp"
#include "GPlatform/Renderer/D3D11RuntimeRenderer.hpp"
#include "GPlatform/Runtime/GameRuntime.hpp"

#include <Windows.h>
#include <shellapi.h>
#include <objbase.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace
{
    constexpr wchar_t PlayerClassName[] = L"GPlatform.Player.Window";
    constexpr wchar_t PlayerTitle[] = L"GPlatform Player";

    struct PlayerHost
    {
        GPlatform::Runtime::GameRuntime runtime;
        GPlatform::Input::InputSystem input;
        GPlatform::Renderer::D3D11RuntimeRenderer renderer;
        HWND window = nullptr;
        bool running = true;
    };

    LRESULT CALLBACK PlayerWindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* player = reinterpret_cast<PlayerHost*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            player = static_cast<PlayerHost*>(create->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(player));
            player->window = window;
        }
        if (player && (message == WM_KILLFOCUS || message == WM_ACTIVATEAPP))
            player->input.ProcessWin32Message(message, wParam, lParam);
        if (player && message == WM_ACTIVATEAPP)
            (void)player->runtime.Audio().SetInterruptionActive(
                GPlatform::Audio::AudioInterruptionReason::ApplicationFocusLost, wParam == FALSE);
        if (player && message == WM_POWERBROADCAST)
        {
            if (wParam == PBT_APMSUSPEND)
                (void)player->runtime.Audio().SetInterruptionActive(
                    GPlatform::Audio::AudioInterruptionReason::SystemSuspended, true);
            else if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND)
                (void)player->runtime.Audio().SetInterruptionActive(
                    GPlatform::Audio::AudioInterruptionReason::SystemSuspended, false);
        }

        switch (message)
        {
        case WM_SIZE:
            if (player && wParam != SIZE_MINIMIZED)
                player->renderer.Resize(LOWORD(lParam), HIWORD(lParam));
            return 0;
        case WM_DESTROY:
            if (player) player->running = false;
            PostQuitMessage(0);
            return 0;
        default:
            if (player) player->input.ProcessWin32Message(message, wParam, lParam);
            return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    bool RegisterGameInput(GPlatform::Input::InputSystem& input)
    {
        using namespace GPlatform::Input;
        return input.BindAction(InputContext::Game, "MoveForward", {InputDevice::Keyboard, 'W'}) &&
            input.BindAction(InputContext::Game, "MoveBackward", {InputDevice::Keyboard, 'S'}) &&
            input.BindAction(InputContext::Game, "MoveLeft", {InputDevice::Keyboard, 'A'}) &&
            input.BindAction(InputContext::Game, "MoveRight", {InputDevice::Keyboard, 'D'}) &&
            input.BindAction(InputContext::Game, "MoveUp", {InputDevice::Keyboard, VK_SPACE}) &&
            input.BindAction(InputContext::Game, "MoveDown", {InputDevice::Keyboard, VK_CONTROL});
    }

    bool LoadGame(GPlatform::Runtime::GameRuntime& runtime, const std::filesystem::path& path)
    {
        if (path.extension() == L".gproj") return runtime.LoadProject(path);
        if (path.extension() == L".gscene") return runtime.LoadScene(path);
        return false;
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
    int argumentCount = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    if (!arguments || argumentCount < 2)
    {
        MessageBoxW(nullptr, L"Usage: GPlatformPlayer.exe <project.gpack | project.gproj | scene.gscene>",
            PlayerTitle, MB_OK | MB_ICONINFORMATION);
        if (arguments) LocalFree(arguments);
        return EXIT_FAILURE;
    }
    std::filesystem::path contentPath(arguments[1]);
    LocalFree(arguments);

    std::filesystem::path extractedPackageRoot;
    if (contentPath.extension() == L".gpack")
    {
        extractedPackageRoot = std::filesystem::temp_directory_path() /
            (L"GPlatformPlayer-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
        std::string packageError;
        if (!GPlatform::Project::AssetCooker::ExtractPackage(contentPath, extractedPackageRoot, &packageError))
        {
            const std::wstring message = packageError.empty()
                ? L"The selected project package could not be extracted."
                : std::wstring(packageError.begin(), packageError.end());
            MessageBoxW(nullptr, message.c_str(), PlayerTitle, MB_OK | MB_ICONERROR);
            return EXIT_FAILURE;
        }
        std::string manifestError;
        if (!GPlatform::Project::ProjectExportService::VerifyEmbeddedManifest(extractedPackageRoot, &manifestError))
        {
            const std::wstring message = manifestError.empty()
                ? L"The embedded export manifest could not be verified."
                : std::wstring(manifestError.begin(), manifestError.end());
            MessageBoxW(nullptr, message.c_str(), PlayerTitle, MB_OK | MB_ICONERROR);
            std::error_code cleanup;
            std::filesystem::remove_all(extractedPackageRoot, cleanup);
            return EXIT_FAILURE;
        }
        contentPath = extractedPackageRoot / L"Project.gproj";
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    PlayerHost player;
    if (!player.runtime.Initialize({}, GPlatform::Core::ConfigurationProfile::Player) || !LoadGame(player.runtime, contentPath) ||
        !RegisterGameInput(player.input) || !player.runtime.Start(player.input))
    {
        const std::string error = player.runtime.GetLastError();
        const std::wstring message = error.empty()
            ? L"The selected project or scene could not be started."
            : std::wstring(error.begin(), error.end());
        MessageBoxW(nullptr, message.c_str(), PlayerTitle, MB_OK | MB_ICONERROR);
        player.runtime.Shutdown();
        CoUninitialize();
        if (!extractedPackageRoot.empty()) { std::error_code cleanup; std::filesystem::remove_all(extractedPackageRoot, cleanup); }
        return EXIT_FAILURE;
    }

    player.renderer.SetVSync(player.runtime.Config().GetBool("renderer.vsync", true));

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = PlayerWindowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    windowClass.lpszClassName = PlayerClassName;
    if (!RegisterClassExW(&windowClass))
    {
        player.runtime.Shutdown();
        CoUninitialize();
        if (!extractedPackageRoot.empty()) { std::error_code cleanup; std::filesystem::remove_all(extractedPackageRoot, cleanup); }
        return EXIT_FAILURE;
    }

    HWND window = CreateWindowExW(0, PlayerClassName, PlayerTitle, WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 1280, 720, nullptr, nullptr, instance, &player);
    if (!window || !player.renderer.Initialize(window))
    {
        if (window) DestroyWindow(window);
        UnregisterClassW(PlayerClassName, instance);
        player.runtime.Shutdown();
        CoUninitialize();
        if (!extractedPackageRoot.empty()) { std::error_code cleanup; std::filesystem::remove_all(extractedPackageRoot, cleanup); }
        return EXIT_FAILURE;
    }

    ShowWindow(window, showCommand);
    UpdateWindow(window);
    auto previousFrame = std::chrono::steady_clock::now();
    MSG message{};
    while (player.running)
    {
        const auto now = std::chrono::steady_clock::now();
        const double delta = std::chrono::duration<double>(now - previousFrame).count();
        previousFrame = now;

        const auto frame = player.runtime.TickFrame(delta,
            [&](GPlatform::Input::InputSystem&)
            {
                // Platform messages are drained inside the pipeline's Input phase,
                // so no simulation or rendering can overtake this frame's input.
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                {
                    if (message.message == WM_QUIT) player.running = false;
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
                return player.running;
            },
            [&](double)
            {
                player.renderer.Render(player.runtime.GetRuntimeScene(), &player.runtime);
            });

        if (!player.running) break;
        if (!frame.completed)
        {
            const std::wstring error = frame.error.empty()
                ? L"Frame execution failed."
                : std::wstring(frame.error.begin(), frame.error.end());
            MessageBoxW(window, error.c_str(), PlayerTitle, MB_OK | MB_ICONERROR);
            player.running = false;
            break;
        }
        Sleep(1);
    }

    player.runtime.Stop();
    player.renderer.Shutdown();
    player.runtime.Shutdown();
    UnregisterClassW(PlayerClassName, instance);
    if (!extractedPackageRoot.empty()) { std::error_code cleanup; std::filesystem::remove_all(extractedPackageRoot, cleanup); }
    CoUninitialize();
    return EXIT_SUCCESS;
}
