#include "GPlatform/Player/PlayerHost.hpp"

#include "GPlatform/Project/AssetCooker.hpp"
#include "GPlatform/Project/ProjectExportService.hpp"

#include <objbase.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <system_error>

namespace
{
    constexpr wchar_t PlayerTitle[] = L"GPlatform Player";

    LRESULT CALLBACK PlayerWindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* player = reinterpret_cast<GPlatform::Player::PlayerHost*>(
            GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE)
        {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            player = static_cast<GPlatform::Player::PlayerHost*>(create->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(player));
        }

        const bool inputMessageForwarded = player &&
            (message == WM_KILLFOCUS || message == WM_ACTIVATEAPP);
        if (inputMessageForwarded)
            player->Input().ProcessWin32Message(message, wParam, lParam);
        if (player && message == WM_ACTIVATEAPP)
            (void)player->Runtime().Audio().SetInterruptionActive(
                GPlatform::Audio::AudioInterruptionReason::ApplicationFocusLost, wParam == FALSE);
        if (player && message == WM_POWERBROADCAST)
        {
            if (wParam == PBT_APMSUSPEND)
                (void)player->Runtime().Audio().SetInterruptionActive(
                    GPlatform::Audio::AudioInterruptionReason::SystemSuspended, true);
            else if (wParam == PBT_APM_RESUMEAUTOMATIC || wParam == PBT_APM_RESUMESUSPEND)
                (void)player->Runtime().Audio().SetInterruptionActive(
                    GPlatform::Audio::AudioInterruptionReason::SystemSuspended, false);
        }

        switch (message)
        {
        case WM_SIZE:
            if (player && wParam != SIZE_MINIMIZED)
                player->Renderer().Resize(LOWORD(lParam), HIWORD(lParam));
            return 0;
        case WM_DESTROY:
            if (player) player->RequestStop();
            PostQuitMessage(0);
            return 0;
        default:
            if (player && !inputMessageForwarded)
                player->Input().ProcessWin32Message(message, wParam, lParam);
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

namespace GPlatform::Player
{
    PlayerHost::~PlayerHost()
    {
        Shutdown();
    }

    void PlayerHost::SetError(std::string message)
    {
        lastError_.assign(message.begin(), message.end());
    }

    bool PlayerHost::LoadContent(const std::filesystem::path& requestedPath)
    {
        try
        {
        std::filesystem::path contentPath = requestedPath;
        if (contentPath.extension() == L".gpack")
        {
            extractedPackageRoot_ = std::filesystem::temp_directory_path() /
                (L"GPlatformPlayer-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                    std::to_wstring(GetTickCount64()));
            std::string packageError;
            if (!Project::AssetCooker::ExtractPackage(contentPath, extractedPackageRoot_, &packageError))
            {
                SetError(packageError.empty() ? "The selected project package could not be extracted." : packageError);
                return false;
            }

            std::string manifestError;
            if (!Project::ProjectExportService::VerifyEmbeddedManifest(extractedPackageRoot_, &manifestError))
            {
                SetError(manifestError.empty() ? "The embedded export manifest could not be verified." : manifestError);
                return false;
            }
            contentPath = extractedPackageRoot_ / L"Project.gproj";
        }

        if (!LoadGame(runtime_, contentPath))
        {
            const auto runtimeError = runtime_.GetLastError();
            SetError(runtimeError.empty() ? "The selected project or scene could not be loaded." : runtimeError);
            return false;
        }
        return true;
        }
        catch (const std::exception& error)
        {
            SetError(error.what());
            return false;
        }
        catch (...)
        {
            SetError("Unexpected exception while preparing player content.");
            return false;
        }
    }

    bool PlayerHost::RegisterWindowClass(HINSTANCE instance)
    {
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = PlayerWindowProcedure;
        windowClass.hInstance = instance;
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        if (windowClassName_.empty())
            windowClassName_ = L"GPlatform.Player.Window." + std::to_wstring(reinterpret_cast<std::uintptr_t>(this));
        windowClass.lpszClassName = windowClassName_.c_str();
        if (!RegisterClassExW(&windowClass))
        {
            SetError("RegisterClassExW failed for the player window.");
            return false;
        }
        classRegistered_ = true;
        return true;
    }

    bool PlayerHost::Initialize(HINSTANCE instance, int showCommand,
        const std::filesystem::path& contentPath)
    {
        if (initialized_) { SetError("PlayerHost is already initialized."); return false; }
        if (!instance || contentPath.empty())
        {
            SetError("PlayerHost requires a module instance and a content path.");
            return false;
        }
        try
        {
        instance_ = instance;
        ownerThread_ = std::this_thread::get_id();
        showCommand_ = showCommand;
        lastError_.clear();

        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(comResult))
        {
            SetError("COM apartment initialization failed.");
            return false;
        }
        comInitialized_ = true;

        if (!runtime_.Initialize({}, Core::ConfigurationProfile::Player))
        {
            SetError(runtime_.GetLastError().empty() ? "Runtime initialization failed." : runtime_.GetLastError());
            Shutdown();
            return false;
        }
        runtimeInitialized_ = true;

        if (!LoadContent(contentPath) || !RegisterGameInput(input_))
        {
            if (lastError_.empty())
                SetError(runtime_.GetLastError().empty() ? "Player content or input initialization failed." : runtime_.GetLastError());
            Shutdown();
            return false;
        }
        renderer_.SetVSync(runtime_.Config().GetBool("renderer.vsync", true));

        if (!RegisterWindowClass(instance_))
        {
            Shutdown();
            return false;
        }

        window_ = CreateWindowExW(0, windowClassName_.c_str(), PlayerTitle, WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT, CW_USEDEFAULT, 1280, 720, nullptr, nullptr, instance_, this);
        if (!window_)
        {
            SetError("CreateWindowExW failed for the player window.");
            Shutdown();
            return false;
        }
        if (!renderer_.Initialize(window_))
        {
            SetError("D3D11 runtime renderer initialization failed.");
            Shutdown();
            return false;
        }
        rendererInitialized_ = true;

        ShowWindow(window_, showCommand_);
        UpdateWindow(window_);
        initialized_ = true;
        running_ = false;
        return true;
        }
        catch (const std::exception& error)
        {
            SetError(error.what());
            Shutdown();
            return false;
        }
        catch (...)
        {
            SetError("Unexpected exception while initializing PlayerHost.");
            Shutdown();
            return false;
        }
    }

    bool PlayerHost::Start()
    {
        if (!IsOwnerThread())
        {
            SetError("PlayerHost::Start must run on the window-owning thread.");
            return false;
        }
        if (!initialized_ || runtimeStarted_)
        {
            SetError("PlayerHost must be initialized and stopped before Start.");
            return false;
        }
        if (!runtime_.Start(input_))
        {
            SetError(runtime_.GetLastError().empty() ? "Player runtime could not start." : runtime_.GetLastError());
            return false;
        }
        runtimeStarted_ = true;
        running_.store(true, std::memory_order_release);
        lastError_.clear();
        return true;
    }

    void PlayerHost::Stop() noexcept
    {
        if (!IsOwnerThread()) return;
        running_.store(false, std::memory_order_release);
        if (runtimeStarted_)
        {
            runtime_.Stop();
            runtimeStarted_ = false;
        }
    }

    bool PlayerHost::IsOwnerThread() const noexcept
    {
        return ownerThread_ == std::this_thread::get_id();
    }

    bool PlayerHost::PumpFrame(double frameDeltaSeconds)
    {
        if (!IsOwnerThread())
        {
            SetError("PlayerHost::PumpFrame must run on the window-owning thread.");
            return false;
        }
        if (!initialized_ || !runtimeStarted_ || !running_.load(std::memory_order_acquire))
            return false;
        if (!std::isfinite(frameDeltaSeconds) || frameDeltaSeconds < 0.0)
        {
            SetError("PlayerHost received an invalid frame delta.");
            running_.store(false, std::memory_order_release);
            return false;
        }

        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                running_.store(false, std::memory_order_release);
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (!running_.load(std::memory_order_acquire)) return false;

        const auto frame = runtime_.TickFrame(frameDeltaSeconds,
            [](Input::InputSystem&) { return true; },
            [&](double)
            {
                renderer_.Render(runtime_.GetRuntimeScene(), &runtime_);
            });
        if (!frame.completed)
        {
            SetError(frame.error.empty() ? "Frame execution failed." : frame.error);
            running_.store(false, std::memory_order_release);
            return false;
        }
        return true;
    }

    int PlayerHost::Run()
    {
        if (!IsOwnerThread() || !initialized_ || !runtimeStarted_ ||
            !running_.load(std::memory_order_acquire))
            return EXIT_FAILURE;

        auto previousFrame = std::chrono::steady_clock::now();
        while (running_.load(std::memory_order_acquire))
        {
            const auto now = std::chrono::steady_clock::now();
            const double delta = std::chrono::duration<double>(now - previousFrame).count();
            previousFrame = now;
            if (!PumpFrame(delta) && running_.load(std::memory_order_acquire))
                return EXIT_FAILURE;
            if (running_.load(std::memory_order_acquire)) Sleep(1);
        }
        return lastError_.empty() ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    void PlayerHost::RequestStop() noexcept
    {
        running_ = false;
    }

    void PlayerHost::Shutdown() noexcept
    {
        if (ownerThread_ != std::thread::id{} && !IsOwnerThread())
        {
            SetError("PlayerHost::Shutdown must run on the window-owning thread.");
            return;
        }
        running_.store(false, std::memory_order_release);
        if (rendererInitialized_)
        {
            renderer_.Shutdown();
            rendererInitialized_ = false;
        }
        if (window_)
        {
            DestroyWindow(window_);
            window_ = nullptr;
        }
        if (classRegistered_ && instance_)
        {
            UnregisterClassW(windowClassName_.c_str(), instance_);
            classRegistered_ = false;
        }
        Stop();
        if (runtimeInitialized_)
        {
            runtime_.Shutdown();
            runtimeInitialized_ = false;
        }
        if (!extractedPackageRoot_.empty())
        {
            std::error_code cleanupError;
            std::filesystem::remove_all(extractedPackageRoot_, cleanupError);
            extractedPackageRoot_.clear();
        }
        if (comInitialized_)
        {
            CoUninitialize();
            comInitialized_ = false;
        }
        initialized_ = false;
        instance_ = nullptr;
        ownerThread_ = {};
        windowClassName_.clear();
    }
}
