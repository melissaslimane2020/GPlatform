#include "GPlatform/Renderer/D3D11Viewport.hpp"

#include <Windows.h>
#include <memory>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>

using namespace GPlatform;

namespace GPlatform::Renderer
{
    struct D3D11ViewportTestAccess
    {
        static bool Project(const D3D11Viewport& viewport, const Modeling::Vec3& point,
            float& x, float& y, float& depth) noexcept
        {
            return viewport.ProjectModelPoint(point, x, y, depth);
        }

        static bool Pick(D3D11Viewport& viewport, int x, int y, bool additive = false) noexcept
        {
            return viewport.PickModelElement(x, y, additive);
        }

        static bool ReportDeviceLoss(D3D11Viewport& viewport) noexcept
        {
            return viewport.m_core.ReportDeviceFailure(DXGI_ERROR_DEVICE_REMOVED);
        }

        static std::uint64_t DeviceGeneration(const D3D11Viewport& viewport) noexcept
        {
            return viewport.m_core.DeviceGeneration();
        }

        static UINT Width(const D3D11Viewport& viewport) noexcept { return viewport.m_width; }
        static UINT Height(const D3D11Viewport& viewport) noexcept { return viewport.m_height; }
        static bool IsMinimized(const D3D11Viewport& viewport) noexcept { return viewport.m_minimized; }
        static bool HasPreviewCameraFit(const D3D11Viewport& viewport) noexcept
        {
            return viewport.m_previewCameraFit;
        }
        static DirectX::XMFLOAT3 CameraFocus(const D3D11Viewport& viewport) noexcept
        {
            return viewport.m_cameraFocus;
        }
        static float CameraDistance(const D3D11Viewport& viewport) noexcept
        {
            return viewport.m_cameraDistance;
        }
    };
}

namespace
{
    HWND CreateParentWindow()
    {
        const HWND parent = CreateWindowExW(0, L"STATIC", L"GPlatform viewport test host",
            WS_POPUP, 0, 0, 900, 700, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        assert(parent != nullptr);
        return parent;
    }

    void TestResizeAndMinimizeLifecycle()
    {
        HWND parent = CreateParentWindow();
        Renderer::D3D11Viewport viewport;
        assert(viewport.Create(parent, GetModuleHandleW(nullptr)));
        assert(viewport.IsReady());

        viewport.Resize(320, 200);
        assert(Renderer::D3D11ViewportTestAccess::Width(viewport) == 320);
        assert(Renderer::D3D11ViewportTestAccess::Height(viewport) == 200);
        assert(viewport.IsReady());

        // The real child-window notification must drive the same resize transaction.
        SendMessageW(viewport.GetWindow(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(512, 384));
        assert(Renderer::D3D11ViewportTestAccess::Width(viewport) == 512);
        assert(Renderer::D3D11ViewportTestAccess::Height(viewport) == 384);
        assert(viewport.IsReady());

        // Minimize notifications carry zero dimensions and must preserve valid targets.
        SendMessageW(viewport.GetWindow(), WM_SIZE, SIZE_MINIMIZED, MAKELPARAM(0, 0));
        assert(Renderer::D3D11ViewportTestAccess::IsMinimized(viewport));
        assert(Renderer::D3D11ViewportTestAccess::Width(viewport) == 512);
        assert(Renderer::D3D11ViewportTestAccess::Height(viewport) == 384);
        assert(viewport.IsReady());
        viewport.Render(nullptr);

        SendMessageW(viewport.GetWindow(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(512, 384));
        assert(!Renderer::D3D11ViewportTestAccess::IsMinimized(viewport));
        assert(viewport.IsReady());
        viewport.Destroy();
        DestroyWindow(parent);
    }

    Modeling::Mesh MakePickingTriangle()
    {
        Modeling::Mesh mesh;
        mesh.vertices = {
            {{-1.0f, -1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},
            {{ 1.0f, -1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},
            {{ 0.0f,  1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}}
        };
        mesh.edges = {{0, 1}, {1, 2}, {2, 0}};
        mesh.faces.push_back({{0, 1, 2}, {0.0f, 0.0f, -1.0f}});
        mesh.indices = {0, 1, 2};
        mesh.SetSelectionMode(Modeling::SelectionMode::Face);
        return mesh;
    }

    void TestPickingAndGizmoDrag()
    {
        HWND parent = CreateParentWindow();
        Renderer::D3D11Viewport viewport;
        assert(viewport.Create(parent, GetModuleHandleW(nullptr)));
        viewport.Resize(640, 480);

        Modeling::Mesh mesh = MakePickingTriangle();
        viewport.SetModelingMesh(&mesh);

        const Modeling::Vec3 faceCenter{0.0f, -1.0f / 3.0f, 0.0f};
        float centerX = 0.0f, centerY = 0.0f, depth = 0.0f;
        assert(Renderer::D3D11ViewportTestAccess::Project(viewport, faceCenter, centerX, centerY, depth));
        const int pickX = static_cast<int>(std::lround(centerX));
        const int pickY = static_cast<int>(std::lround(centerY));
        SendMessageW(viewport.GetWindow(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(pickX, pickY));
        SendMessageW(viewport.GetWindow(), WM_LBUTTONUP, 0, MAKELPARAM(pickX, pickY));
        assert(mesh.selectedFaces.size() == 1 && mesh.selectedFaces.front() == 0);

        // Hit the rendered X handle, then move along its projected direction.
        const Modeling::Vec3 xTip = faceCenter + Modeling::Vec3{0.72f, 0.0f, 0.0f};
        float tipX = 0.0f, tipY = 0.0f, tipDepth = 0.0f;
        assert(Renderer::D3D11ViewportTestAccess::Project(viewport, xTip, tipX, tipY, tipDepth));
        const int handleX = static_cast<int>(std::lround(centerX + (tipX - centerX) * 0.55f));
        const int handleY = static_cast<int>(std::lround(centerY + (tipY - centerY) * 0.55f));
        const int moveX = handleX + static_cast<int>(std::lround((tipX - centerX) * 0.30f));
        const int moveY = handleY + static_cast<int>(std::lround((tipY - centerY) * 0.30f));
        const float originalX = mesh.vertices.front().position.x;
        SendMessageW(viewport.GetWindow(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(handleX, handleY));
        SendMessageW(viewport.GetWindow(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(moveX, moveY));
        SendMessageW(viewport.GetWindow(), WM_LBUTTONUP, 0, MAKELPARAM(moveX, moveY));
        assert(std::abs(mesh.vertices.front().position.x - originalX) > 1.0e-4f);

        // Losing mouse capture mid-drag rolls the edit back instead of leaving an untracked mutation.
        const Modeling::Vec3 movedCenter{
            (mesh.vertices[0].position.x + mesh.vertices[1].position.x + mesh.vertices[2].position.x) / 3.0f,
            (mesh.vertices[0].position.y + mesh.vertices[1].position.y + mesh.vertices[2].position.y) / 3.0f,
            (mesh.vertices[0].position.z + mesh.vertices[1].position.z + mesh.vertices[2].position.z) / 3.0f
        };
        float movedCenterX = 0.0f, movedCenterY = 0.0f, movedDepth = 0.0f;
        float movedTipX = 0.0f, movedTipY = 0.0f, movedTipDepth = 0.0f;
        assert(Renderer::D3D11ViewportTestAccess::Project(viewport, movedCenter,
            movedCenterX, movedCenterY, movedDepth));
        assert(Renderer::D3D11ViewportTestAccess::Project(viewport,
            movedCenter + Modeling::Vec3{0.72f, 0.0f, 0.0f}, movedTipX, movedTipY, movedTipDepth));
        const int cancelX = static_cast<int>(std::lround(movedCenterX + (movedTipX - movedCenterX) * 0.55f));
        const int cancelY = static_cast<int>(std::lround(movedCenterY + (movedTipY - movedCenterY) * 0.55f));
        const int cancelMoveX = cancelX + static_cast<int>(std::lround((movedTipX - movedCenterX) * 0.30f));
        const int cancelMoveY = cancelY + static_cast<int>(std::lround((movedTipY - movedCenterY) * 0.30f));
        const float beforeInterruptedDrag = mesh.vertices.front().position.x;
        SendMessageW(viewport.GetWindow(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(cancelX, cancelY));
        SendMessageW(viewport.GetWindow(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(cancelMoveX, cancelMoveY));
        assert(std::abs(mesh.vertices.front().position.x - beforeInterruptedDrag) > 1.0e-4f);
        SendMessageW(viewport.GetWindow(), WM_CAPTURECHANGED, 0, 0);
        assert(std::abs(mesh.vertices.front().position.x - beforeInterruptedDrag) < 1.0e-5f);
        if (GetCapture() == viewport.GetWindow()) ReleaseCapture();

        // Corrupt topology must be rejected, never dereferenced by edge/face picking.
        mesh.ClearSelection();
        mesh.SetSelectionMode(Modeling::SelectionMode::Edge);
        mesh.edges = {{(std::numeric_limits<std::uint32_t>::max)(), 1}};
        assert(!Renderer::D3D11ViewportTestAccess::Pick(viewport, pickX, pickY));

        mesh.SetSelectionMode(Modeling::SelectionMode::Face);
        mesh.faces = {{{0, 1, (std::numeric_limits<std::uint32_t>::max)()}, {}}};
        assert(!Renderer::D3D11ViewportTestAccess::Pick(viewport, pickX, pickY));

        viewport.SetModelingMesh(nullptr);
        viewport.Destroy();
        DestroyWindow(parent);
    }

    void TestPreviewCameraFramesOriginalMeshCoordinates()
    {
        HWND parent = CreateParentWindow();
        Renderer::D3D11Viewport viewport;
        assert(viewport.Create(parent, GetModuleHandleW(nullptr)));
        viewport.Resize(800, 600);

        auto mesh = std::make_shared<Project::MeshAsset>();
        mesh->vertices = {
            {{10.0f, -4.0f, 2.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
            {{14.0f, -4.0f, 2.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
            {{10.0f,  2.0f, 8.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}}
        };
        mesh->indices = {0, 1, 2};
        assert(viewport.SetPreviewMesh(mesh));

        assert(Renderer::D3D11ViewportTestAccess::HasPreviewCameraFit(viewport));
        const auto focus = Renderer::D3D11ViewportTestAccess::CameraFocus(viewport);
        assert(std::abs(focus.x - 12.0f) < 1.0e-5f);
        assert(std::abs(focus.y + 1.0f) < 1.0e-5f);
        assert(std::abs(focus.z - 5.0f) < 1.0e-5f);
        assert(Renderer::D3D11ViewportTestAccess::CameraDistance(viewport) > 4.0f);

        assert(viewport.SetPreviewMesh(nullptr));
        assert(!Renderer::D3D11ViewportTestAccess::HasPreviewCameraFit(viewport));
        viewport.Destroy();
        DestroyWindow(parent);
    }

    void TestDeviceRecoveryRecreatesViewportResources()
    {
        HWND parent = CreateParentWindow();
        Renderer::D3D11Viewport viewport;
        assert(viewport.Create(parent, GetModuleHandleW(nullptr)));

        auto retainedMesh = std::make_shared<Project::MeshAsset>();
        Project::MeshVertex a{}, b{}, c{};
        a.position[0] = -0.5f; a.position[1] = -0.5f;
        b.position[0] = 0.5f;  b.position[1] = -0.5f;
        c.position[1] = 0.5f;
        retainedMesh->vertices = {a, b, c};
        retainedMesh->indices = {0, 1, 2};
        assert(viewport.SetPreviewMesh(retainedMesh));
        assert(viewport.SetModelAsset("device-recovery-test-model", retainedMesh));

        const std::uint64_t previousGeneration =
            Renderer::D3D11ViewportTestAccess::DeviceGeneration(viewport);
        assert(Renderer::D3D11ViewportTestAccess::ReportDeviceLoss(viewport));
        assert(!viewport.IsReady());

        // Recovery is part of the normal render lifecycle, including overlay resources.
        viewport.Render(nullptr);
        assert(viewport.IsReady());
        assert(Renderer::D3D11ViewportTestAccess::DeviceGeneration(viewport) > previousGeneration);
        viewport.Render(nullptr);

        // A resize arriving while the device is lost must recover first, then apply the new size.
        const std::uint64_t recoveredGeneration =
            Renderer::D3D11ViewportTestAccess::DeviceGeneration(viewport);
        assert(Renderer::D3D11ViewportTestAccess::ReportDeviceLoss(viewport));
        viewport.Resize(800, 600);
        assert(viewport.IsReady());
        assert(Renderer::D3D11ViewportTestAccess::DeviceGeneration(viewport) > recoveredGeneration);
        assert(Renderer::D3D11ViewportTestAccess::Width(viewport) == 800);
        assert(Renderer::D3D11ViewportTestAccess::Height(viewport) == 600);

        viewport.Destroy();
        DestroyWindow(parent);
    }
}

int main()
{
    TestResizeAndMinimizeLifecycle();
    TestPickingAndGizmoDrag();
    TestPreviewCameraFramesOriginalMeshCoordinates();
    TestDeviceRecoveryRecreatesViewportResources();
    return 0;
}
