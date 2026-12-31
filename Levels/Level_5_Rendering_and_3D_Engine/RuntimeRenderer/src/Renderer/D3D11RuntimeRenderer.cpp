#include "GPlatform/Renderer/D3D11RuntimeRenderer.hpp"
#include "GPlatform/Runtime/GameplaySystems.hpp"
#include "GPlatform/Runtime/Internal/GameRuntime.hpp"

#include <DirectXMath.h>


#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

namespace GPlatform::Renderer
{
    using namespace DirectX;

    bool D3D11RuntimeRenderer::Initialize(HWND window) noexcept
    {
        if (!window || m_core.IsReady()) return false;
        m_window = window;
        RECT client{};
        if (!GetClientRect(window, &client)) return false;
        m_width = static_cast<UINT>((client.right > client.left) ? client.right - client.left : 1);
        m_height = static_cast<UINT>((client.bottom > client.top) ? client.bottom - client.top : 1);
        if (!CreateDeviceAndSwapChain() || !m_sceneRenderer.Initialize())
        {
            Shutdown();
            return false;
        }
        return true;
    }

    bool D3D11RuntimeRenderer::CreateDeviceAndSwapChain() noexcept { return m_core.Initialize(m_window,m_width,m_height); }

    void D3D11RuntimeRenderer::Resize(const UINT width, const UINT height) noexcept
    {
        if (!IsReady() || width == 0 || height == 0) return;
        if (m_core.Resize(width, height))
        {
            m_width = width;
            m_height = height;
        }
    }

    void D3D11RuntimeRenderer::Render(const Scene::Scene* scene, Runtime::GameRuntime* runtime) noexcept
    {
        if (!IsReady() || m_width == 0 || m_height == 0) return;
        if (runtime) (void)m_assetResolver.Synchronize(*runtime, scene, m_sceneRenderer);
        constexpr float clearColor[]{0.055f, 0.065f, 0.09f, 1.0f};
        if (!m_core.BeginFrame(clearColor)) return;
        const float aspect = static_cast<float>(m_width) / static_cast<float>(m_height);
        XMMATRIX view = XMMatrixLookAtLH(XMVectorSet(4.0f,3.0f,-6.0f,0.0f),
            XMVectorZero(),XMVectorSet(0.0f,1.0f,0.0f,0.0f));
        XMMATRIX projection = XMMatrixPerspectiveFovLH(XMConvertToRadians(55.0f),aspect,0.1f,1000.0f);
        if(scene)
        {
            const Scene::EntityId cameraId=Runtime::SelectPrimaryCamera(scene->world);
            const auto* camera=cameraId?scene->world.GetComponent<Runtime::CameraComponent>(cameraId):nullptr;
            if(camera&&camera->matricesValid)
            {
                const auto& v=camera->view;const auto& p=camera->projection;
                view=XMMatrixTranspose(XMMatrixSet(v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8],v[9],v[10],v[11],v[12],v[13],v[14],v[15]));
                projection=XMMatrixTranspose(XMMatrixSet(p[0],p[1],p[2],p[3],p[4],p[5],p[6],p[7],p[8],p[9],p[10],p[11],p[12],p[13],p[14],p[15]));
                projection.r[0]=XMVectorSet(camera->projection[5]/aspect,0.0f,0.0f,0.0f);
            }
        }
        m_sceneRenderer.RenderScene(scene,view,projection,false,0.0f);
        m_core.Present(m_vsync);
    }

    void D3D11RuntimeRenderer::Shutdown() noexcept
    {
        m_assetResolver.Reset(m_sceneRenderer);
        m_sceneRenderer.Shutdown();
        m_core.Shutdown();
        m_window = nullptr;
        m_width = m_height = 1;
    }

}

