#pragma once

#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Renderer/D3D11RenderCore.hpp"
#include "GPlatform/Renderer/D3D11SceneRenderer.hpp"
#include "GPlatform/Renderer/RuntimeAssetResolver.hpp"
#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <vector>

namespace GPlatform::Runtime { class GameRuntime; }

namespace GPlatform::Renderer
{
    // Standalone scene renderer. The host owns the HWND and message pump;
    // this class owns D3D11 device, swap-chain, frame targets and draw resources.
    class D3D11RuntimeRenderer final
    {
    public:
        D3D11RuntimeRenderer() noexcept : m_sceneRenderer(m_core) {}
        ~D3D11RuntimeRenderer() = default;
        D3D11RuntimeRenderer(const D3D11RuntimeRenderer&) = delete;
        D3D11RuntimeRenderer& operator=(const D3D11RuntimeRenderer&) = delete;

        [[nodiscard]] bool Initialize(HWND window) noexcept;
        void Resize(UINT width, UINT height) noexcept;
        void SetVSync(bool enabled) noexcept { m_vsync = enabled; }
        void Render(const Scene::Scene* scene, Runtime::GameRuntime* runtime = nullptr) noexcept;
        void Shutdown() noexcept;
        [[nodiscard]] std::vector<std::string> AssetDependencyIds() const { return m_assetResolver.DependencyAssetIds(); }
        [[nodiscard]] bool IsAssetDependencyFailed(const std::string& id) const noexcept { return m_assetResolver.IsDependencyFailed(id); }\n        [[nodiscard]] bool IsAssetDependencyPending(const std::string& id) const noexcept { return m_assetResolver.IsDependencyPending(id); }
        [[nodiscard]] bool IsReady() const noexcept
        {
            return m_core.IsReady();
        }

    private:
        [[nodiscard]] bool CreateDeviceAndSwapChain() noexcept;

        HWND m_window = nullptr;
        UINT m_width = 1;
        UINT m_height = 1;
        bool m_vsync = true;
        D3D11RenderCore m_core;
        D3D11SceneRenderer m_sceneRenderer;
        RuntimeAssetResolver m_assetResolver;
    };
}
