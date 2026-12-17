#pragma once

#include "GPlatform/Input/InputSystem.hpp"
#include "GPlatform/Renderer/D3D11RuntimeRenderer.hpp"
#include "GPlatform/Runtime/GameRuntime.hpp"

#include <Windows.h>
#include <atomic>
#include <filesystem>
#include <string>
#include <thread>

namespace GPlatform::Player
{
    // Owns the complete standalone Windows player session: COM apartment,
    // package extraction, runtime, input, native window, renderer and message loop.
    // Initialize/Run/Shutdown are deliberately split so an embedding host and
    // lifecycle adapters can control the real player instead of duplicating PlayerMain.
    class PlayerHost final
    {
    public:
        PlayerHost(std::shared_ptr<Runtime::GameRuntime> runtime,
            std::shared_ptr<Input::InputSystem> input);
        ~PlayerHost();

        PlayerHost(const PlayerHost&) = delete;
        PlayerHost& operator=(const PlayerHost&) = delete;

        [[nodiscard]] bool Initialize(HINSTANCE instance, int showCommand);
        [[nodiscard]] bool Start();
        void Stop() noexcept;
        // Advances one real Windows message/input/simulation/render frame.
        // This is the non-blocking entry point for embedding hosts and subsystem loops.
        [[nodiscard]] bool PumpFrame(double frameDeltaSeconds);
        [[nodiscard]] int Run();
        // RequestStop is safe from another thread; Stop and Shutdown must run
        // on the owning host thread after Run has returned.
        void RequestStop() noexcept;
        void Shutdown() noexcept;

        [[nodiscard]] bool IsInitialized() const noexcept { return initialized_; }
        [[nodiscard]] bool IsRunning() const noexcept { return running_.load(std::memory_order_acquire); }
        [[nodiscard]] HWND Window() const noexcept { return window_; }
        [[nodiscard]] const std::wstring& LastError() const noexcept { return lastError_; }
        [[nodiscard]] Runtime::GameRuntime& Runtime() noexcept { return *runtime_; }
        [[nodiscard]] Input::InputSystem& Input() noexcept { return *input_; }
        [[nodiscard]] const std::shared_ptr<Runtime::GameRuntime>& RuntimeHandle() const noexcept { return runtime_; }
        [[nodiscard]] const std::shared_ptr<Input::InputSystem>& InputHandle() const noexcept { return input_; }
        [[nodiscard]] Renderer::D3D11RuntimeRenderer& Renderer() noexcept { return renderer_; }

    private:
        [[nodiscard]] bool RegisterWindowClass(HINSTANCE instance);
        [[nodiscard]] bool IsOwnerThread() const noexcept;
        void SetError(std::string message);

        std::shared_ptr<Runtime::GameRuntime> runtime_;
        std::shared_ptr<Input::InputSystem> input_;
        Renderer::D3D11RuntimeRenderer renderer_;
        HINSTANCE instance_ = nullptr;
        std::wstring windowClassName_;
        std::thread::id ownerThread_{};
        HWND window_ = nullptr;
        std::wstring lastError_;
        bool classRegistered_ = false;
        bool comInitialized_ = false;
        bool rendererInitialized_ = false;
        bool initialized_ = false;
        std::atomic_bool running_{false};
        int showCommand_ = SW_SHOW;
    };
}
