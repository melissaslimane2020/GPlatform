#pragma once
#include "GPlatform/Renderer/SceneRenderer.hpp"
#include "GPlatform/Renderer/SkinningPass.hpp"
#include "GPlatform/Project/AssetPipeline.hpp"
#include "GPlatform/Renderer/D3D11RenderCore.hpp"
#include "GPlatform/Scene/RenderSnapshot.hpp"
#include <DirectXMath.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <memory>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
namespace GPlatform::Renderer
{
 class D3D11SceneRenderer final : public SceneRenderer
 {
 public:
  explicit D3D11SceneRenderer(D3D11RenderCore& core) noexcept : m_core(core) {}
  ~D3D11SceneRenderer() override;
  D3D11SceneRenderer(const D3D11SceneRenderer&) = delete;
  D3D11SceneRenderer& operator=(const D3D11SceneRenderer&) = delete;
  [[nodiscard]] bool Initialize() noexcept override;
  [[nodiscard]] bool IsInitialized() const noexcept override { std::lock_guard lock(m_resourceMutex); return m_initialized; }
  void Render(const SceneRenderRequest& request) noexcept override;
  void RenderScene(const Scene::Scene*, const DirectX::XMMATRIX&, const DirectX::XMMATRIX&, bool editorModelingActive, float fallbackRotation) noexcept;
  void Shutdown() noexcept override;
  [[nodiscard]] bool SetPreviewMesh(std::shared_ptr<const Project::MeshAsset>) noexcept;
  [[nodiscard]] bool SetModelAsset(const std::string&, std::shared_ptr<const Project::MeshAsset>) noexcept;
  [[nodiscard]] bool SetMaterialAsset(const std::string&, std::shared_ptr<const Project::MaterialDefinition>) noexcept;
  [[nodiscard]] bool SetTextureAsset(const std::string&, std::shared_ptr<const Project::TextureAsset>) noexcept;
  [[nodiscard]] bool SetSkinningData(const std::string&, std::vector<SkinningInfluence>, std::vector<std::array<float,16>>, std::vector<std::array<float,16>>) noexcept;
  [[nodiscard]] bool SetSkinningPose(const std::string&, const std::vector<std::array<float,16>>&) noexcept;
  void RemoveSkinningData(const std::string&) noexcept;
  void RemoveModelAsset(const std::string&) noexcept;
  void RemoveMaterialAsset(const std::string&) noexcept;
  void RemoveTextureAsset(const std::string&) noexcept;
  void ClearModelAssets() noexcept;
 private:
  friend struct D3D11SceneRendererTestAccess;
  struct GPUModelResource
  {
   Microsoft::WRL::ComPtr<ID3D11Buffer> vertexBuffer,indexBuffer;
   struct Batch { UINT firstIndex=0,indexCount=0; float diffuse[4]{1,1,1,1}; std::string materialAssetId,textureAssetId; Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> texture; };
   UINT indexCount=0;
   Scene::RenderBounds localBounds{};
   bool hasLocalBounds=false;
   std::vector<Batch> batches;
   std::vector<SkinningVertex> baseSkinningVertices;
   std::vector<std::array<float,16>> bonePalette;
   bool gpuSkinningEnabled=false;
  };
  struct SkinningBinding { std::vector<SkinningInfluence> influences; std::vector<std::array<float,16>> inverseBindMatrices; std::vector<std::array<float,16>> jointGlobalPose; std::vector<std::array<float,16>> bonePalette;
  };
  [[nodiscard]] bool UploadPreviewMesh() noexcept;
  void ReleaseDeviceResources() noexcept;
  [[nodiscard]] bool RestoreDeviceResources() noexcept;
  [[nodiscard]] bool UploadModel(const Project::MeshAsset&, GPUModelResource&) noexcept;
  [[nodiscard]] bool ApplySkinningBinding(const std::string&, const SkinningBinding&) noexcept;
  D3D11RenderCore& m_core;
  std::uint64_t m_deviceCallbackToken = 0;
  bool m_initialized = false;
  // Serializes immediate-context use with all GPU-resource map mutations and releases.
  // The owning scene itself must remain stable for the duration of RenderScene.
  mutable std::mutex m_resourceMutex;
  Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vertexShader;
  Microsoft::WRL::ComPtr<ID3D11PixelShader> m_pixelShader;
  Microsoft::WRL::ComPtr<ID3D11InputLayout> m_inputLayout;
  Microsoft::WRL::ComPtr<ID3D11Buffer> m_gridVertexBuffer,m_constantBuffer,m_materialBuffer,m_skinningConstantBuffer;
  Microsoft::WRL::ComPtr<ID3D11SamplerState> m_materialSampler;
  std::unordered_map<std::wstring,Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> m_gpuTextures;
  Microsoft::WRL::ComPtr<ID3D11Buffer> m_previewVertexBuffer,m_previewIndexBuffer;
  std::shared_ptr<const Project::MeshAsset> m_previewMesh;
  UINT m_previewIndexCount=0,m_gridVertexCount=0;
  std::unordered_map<std::string,GPUModelResource> m_gpuModels;
  std::unordered_map<std::string,SkinningBinding> m_skinningBindings;
  std::unordered_map<std::string,std::shared_ptr<const Project::MeshAsset>> m_modelAssets;
  std::unordered_map<std::string,std::shared_ptr<const Project::MaterialDefinition>> m_materialAssets;
  std::unordered_map<std::string,std::shared_ptr<const Project::TextureAsset>> m_textureAssets;
  std::unordered_map<std::string,GPUModelResource::Batch> m_gpuMaterials;
  std::unordered_map<std::string,std::string> m_materialTextureAssetIds;
  std::unordered_map<std::string,Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> m_gpuTextureAssets;
 };
}