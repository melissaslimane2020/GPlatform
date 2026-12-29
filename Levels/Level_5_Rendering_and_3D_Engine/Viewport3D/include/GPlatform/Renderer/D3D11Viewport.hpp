#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "GPlatform/Scene/Scene.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Modeling/Geometry/Mesh.hpp"
#include "GPlatform/Modeling/Geometry/UndoRedoStack.hpp"
#include "GPlatform/Renderer/D3D11RenderCore.hpp"
#include "GPlatform/Renderer/D3D11SceneRenderer.hpp"
#include "GPlatform/Renderer/D3D11VideoFramePresenter.hpp"
#include <Windows.h>
#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <memory>
#include <cstdint>
#include <mutex>
#include <array>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>
#include <utility>

namespace GPlatform::Renderer
{
    class D3D11Viewport final
    {
    public:
        D3D11Viewport() noexcept : m_sceneRenderer(m_core), m_videoPresenter(m_core) {}
        ~D3D11Viewport() { Destroy(); }
        D3D11Viewport(const D3D11Viewport&) = delete;
        D3D11Viewport& operator=(const D3D11Viewport&) = delete;

        [[nodiscard]] bool Create(HWND parent, HINSTANCE instance);
        void Resize(int width, int height) noexcept;
        void SetVSync(bool enabled) noexcept { m_vsync = enabled; }
        [[nodiscard]] bool SetPreviewMesh(std::shared_ptr<const Project::MeshAsset> mesh) noexcept;
        // The decoded frame is uploaded on the viewport/render thread, never by the decoder worker.
        void SetVideoPreviewFrame(std::shared_ptr<const Media::DecodedSample> frame) noexcept;
        [[nodiscard]] bool SetModelAsset(const std::string& assetGuid, std::shared_ptr<const Project::MeshAsset> mesh) noexcept;
        void ClearModelAssets() noexcept;
        enum class TransformTool : std::uint8_t { Translate, Rotate, Scale };
        void SetModelingMesh(Modeling::Mesh* mesh) noexcept;
        void SetSelectionMode(Modeling::SelectionMode mode) noexcept;
        void MarkModelingMeshDirty() noexcept { m_editableMeshDirty = true; }
        void SetTransformTool(TransformTool tool) noexcept { m_transformTool = tool; }
        void SetSelectedEntity(Scene::EntityId entity) noexcept { m_selectedSceneEntity = entity; }
        using EntityTransformChangedCallback = std::function<void(Scene::EntityId, const Scene::TransformComponent&, const Scene::TransformComponent&)>;
        void SetEntityTransformChangedCallback(EntityTransformChangedCallback callback) { m_entityTransformChangedCallback = std::move(callback); }
        void Render(Scene::Scene* scene) noexcept;
        using EntitySelectionCallback = std::function<void(Scene::EntityId)>;
        using EntityContextCallback = std::function<void(Scene::EntityId, POINT)>;
        void SetEntitySelectionCallback(EntitySelectionCallback callback) { m_entitySelectionCallback = std::move(callback); }
        void SetEntityContextCallback(EntityContextCallback callback) { m_entityContextCallback = std::move(callback); }
        void Destroy() noexcept;
        [[nodiscard]] HWND GetWindow() const noexcept { return m_window; }
        [[nodiscard]] bool IsReady() const noexcept
        {
            return m_core.IsReady() && m_sceneRenderer.IsInitialized() &&
                m_videoPresenter.IsInitialized() && m_editorOverlayConstantBuffer != nullptr;
        }

    private:
        friend struct D3D11ViewportTestAccess;
        static LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
        [[nodiscard]] bool CreateDeviceAndSwapChain() noexcept;
        void CancelActiveInteraction() noexcept;
        HWND m_window = nullptr;
        D3D11RenderCore m_core;
        D3D11SceneRenderer m_sceneRenderer;
        D3D11VideoFramePresenter m_videoPresenter;
        std::uint64_t m_deviceResourceCallbackId = 0;
        std::mutex m_videoFrameMutex;
        std::shared_ptr<const Media::DecodedSample> m_pendingVideoFrame;
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_editorOverlayConstantBuffer;
        UINT m_width = 1;
        UINT m_height = 1;
        float m_rotation = 0.0f;
        float m_cameraYaw = 0.0f;
        float m_cameraPitch = 0.28f;
        float m_cameraDistance = 7.0f;
        DirectX::XMFLOAT3 m_cameraFocus{0.0f, 0.0f, 0.0f};
        float m_previewCameraRadius = 0.0f;
        bool m_previewCameraFit = false;
        bool m_vsync = true;
        bool m_minimized = false;
        Modeling::Mesh* m_modelingMesh = nullptr;
        TransformTool m_transformTool = TransformTool::Translate;
        bool m_editableMeshDirty = false;
        bool m_orbitDragging = false;
        bool m_modelDragging = false;
        Modeling::Mesh m_dragBefore;
        Modeling::UndoRedoStack m_modelingUndo;
        POINT m_dragStart{};
        bool m_boxSelecting = false;
        int m_dragAxis = -1;
        POINT m_dragAxisStart{};
        POINT m_dragAxisEnd{};
        POINT m_boxStart{};
        Modeling::Vec3 m_dragSelectionCenter{};
        [[nodiscard]] bool PickModelElement(int x, int y, bool additive) noexcept;
        [[nodiscard]] Scene::EntityId PickSceneEntity(int x, int y) const noexcept;
        [[nodiscard]] bool PickEntityGizmoAxis(int x, int y, int& axis, POINT& start, POINT& end) const noexcept;
        struct ModelPickBounds { std::array<float, 3> center{}; float radius = 0.5f; };
        std::unordered_map<std::string, ModelPickBounds> m_modelPickBounds;
        std::unordered_map<std::string, std::shared_ptr<const Project::MeshAsset>> m_modelPickMeshes;
        Scene::Scene* m_sceneForPicking = nullptr;
        DirectX::XMMATRIX m_pickView{};
        DirectX::XMMATRIX m_pickProjection{};
        bool m_hasPickMatrices = false;
        EntitySelectionCallback m_entitySelectionCallback;
        EntityContextCallback m_entityContextCallback;
        EntityTransformChangedCallback m_entityTransformChangedCallback;
        Scene::EntityId m_selectedSceneEntity = 0;
        bool m_entityTransformDragging = false;
        int m_entityTransformAxis = -1;
        POINT m_entityTransformStart{};
        POINT m_entityTransformEnd{};
        POINT m_entityTransformMouseStart{};
        Scene::TransformComponent m_entityTransformBefore{};
        bool m_rightClickCandidate = false;
        bool m_rightButtonDragged = false;
        POINT m_rightButtonDown{};
        void UpdateEditableMeshPreview() noexcept;
        void UpdatePreviewCamera(const Project::MeshAsset* mesh) noexcept;
        void RenderEditorOverlay(const DirectX::XMMATRIX& view, const DirectX::XMMATRIX& projection) noexcept;
        [[nodiscard]] bool ProjectModelPoint(const Modeling::Vec3& point, float& x, float& y, float& depth) const noexcept;
        POINT m_lastMouse{};
    };
}
