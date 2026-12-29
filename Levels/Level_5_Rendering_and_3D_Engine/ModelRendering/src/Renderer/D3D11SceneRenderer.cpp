#include "GPlatform/Renderer/D3D11SceneRenderer.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"
#include "PBRVertexShaderSource.hpp"
#include "GPlatform/Renderer/SkinningPass.hpp"
#include "GPlatform/Renderer/FrustumCulling.hpp"
#include "GPlatform/Runtime/GameplaySystems.hpp"
#include <d3dcompiler.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <vector>
#include <unordered_set>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
namespace GPlatform::Renderer
{
 namespace
 {
  using Microsoft::WRL::ComPtr;
  using namespace DirectX;
  struct Vertex { XMFLOAT3 position; XMFLOAT3 color; XMFLOAT3 normal; XMFLOAT4 tangent; XMFLOAT2 texcoord; UINT jointIndices[4]{}; float jointWeights[4]{}; };
  struct SkinningConstants { XMFLOAT4X4 bonePalette[SkinningPass::MaxGpuBoneCount]{}; UINT enabled=0; float padding[3]{}; };
  struct MatrixConstants { XMMATRIX world; XMMATRIX worldViewProjection; XMMATRIX normalMatrix; XMFLOAT4 cameraPosition; };
  struct MaterialConstants { XMFLOAT4 diffuseColor{1,1,1,1}; UINT hasTexture=0; float padding[3]{}; };
  bool CompileShader(const char* source,const char* entry,const char* target,ComPtr<ID3DBlob>& bytecode) noexcept
  { ComPtr<ID3DBlob> errors; return SUCCEEDED(D3DCompile(source,std::char_traits<char>::length(source),nullptr,nullptr,nullptr,entry,target,D3DCOMPILE_ENABLE_STRICTNESS,0,&bytecode,&errors)); }
 }
D3D11SceneRenderer::~D3D11SceneRenderer()
{
    Shutdown();
}

bool D3D11SceneRenderer::Initialize() noexcept
    {
        if (!m_core.IsReady()) return false;
        if (m_deviceCallbackToken == 0)
        {
            m_deviceCallbackToken = m_core.RegisterDeviceResourceCallbacks(
                [this] { ReleaseDeviceResources(); },
                [this](ID3D11Device*, std::uint64_t) { return RestoreDeviceResources(); });
            if (m_deviceCallbackToken == 0) return false;
        }
        std::lock_guard lock(m_resourceMutex);
        if (m_initialized) return true;
        constexpr char shaderSource[] = R"(
            cbuffer SceneConstants : register(b0)
            {
                matrix World;
                matrix WorldViewProjection;
                matrix NormalMatrix;
                float4 CameraPosition;
            };
            cbuffer MaterialConstants : register(b1) { float4 DiffuseColor; uint HasTexture; float3 MaterialPadding; };
            Texture2D DiffuseTexture : register(t0);
            SamplerState MaterialSampler : register(s0);
            struct VSOutput
            {
                float4 position : SV_POSITION;
                float3 worldPosition : POSITION0;
                float3 color : COLOR;
                float3 normal : NORMAL;
                float4 tangent : TANGENT;
                float2 uv : TEXCOORD0;
            };
            float4 PSMain(VSOutput input) : SV_TARGET
            {
                float4 texel = HasTexture != 0 ? DiffuseTexture.Sample(MaterialSampler, input.uv) : float4(1, 1, 1, 1);
                float3 normal = normalize(input.normal);
                float3 tangent = normalize(input.tangent.xyz - normal * dot(input.tangent.xyz, normal));
                float3 bitangent = normalize(cross(normal, tangent)) * input.tangent.w;
                float3 lightDirection = normalize(float3(-0.45f, 0.80f, -0.35f));
                float3 viewDirection = normalize(CameraPosition.xyz - input.worldPosition);
                float3 halfVector = normalize(lightDirection + viewDirection);
                float diffuse = saturate(dot(normal, lightDirection));
                float tangentAlignment = dot(halfVector, tangent);
                float bitangentAlignment = dot(halfVector, bitangent);
                float anisotropicLobe = pow(saturate(1.0f - tangentAlignment * tangentAlignment), 8.0f)
                    * pow(saturate(1.0f - bitangentAlignment * bitangentAlignment), 2.0f);
                float specular = pow(saturate(dot(normal, halfVector)), 24.0f)
                    * (0.65f + 0.35f * anisotropicLobe);
                float3 baseColor = input.color * DiffuseColor.rgb * texel.rgb;
                float3 litColor = baseColor * (0.22f + 0.78f * diffuse) + specular * 0.18f;
                return float4(litColor, DiffuseColor.a * texel.a);
            }
        )";

        ComPtr<ID3DBlob> vertexCode;
        ComPtr<ID3DBlob> pixelCode;
        if (!CompileShader(Shaders::PBRVertexShaderSource, "VSMain", "vs_4_0", vertexCode) ||
            !CompileShader(shaderSource, "PSMain", "ps_4_0", pixelCode))
            return false;

        if (FAILED(m_core.Device()->CreateVertexShader(vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(),
            nullptr, &m_vertexShader))) return false;
        if (FAILED(m_core.Device()->CreatePixelShader(pixelCode->GetBufferPointer(), pixelCode->GetBufferSize(),
            nullptr, &m_pixelShader))) return false;

        constexpr D3D11_INPUT_ELEMENT_DESC layout[]{
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, position), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, color), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, normal), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, tangent), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, texcoord), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_UINT, 0, offsetof(Vertex, jointIndices), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, jointWeights), D3D11_INPUT_PER_VERTEX_DATA, 0}
        };
        if (FAILED(m_core.Device()->CreateInputLayout(layout, static_cast<UINT>(std::size(layout)),
            vertexCode->GetBufferPointer(), vertexCode->GetBufferSize(), &m_inputLayout))) return false;

        D3D11_BUFFER_DESC constantsDescription{};
        constantsDescription.ByteWidth = sizeof(MatrixConstants);
        constantsDescription.Usage = D3D11_USAGE_DEFAULT;
        constantsDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (!m_core.CreateBuffer(constantsDescription, nullptr, &m_constantBuffer)) return false;
        D3D11_BUFFER_DESC materialDescription{};
        materialDescription.ByteWidth = sizeof(MaterialConstants);
        materialDescription.Usage = D3D11_USAGE_DEFAULT;
        materialDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (!m_core.CreateBuffer(materialDescription, nullptr, &m_materialBuffer)) return false;
        D3D11_BUFFER_DESC skinningDescription{};
        skinningDescription.ByteWidth = sizeof(SkinningConstants);
        skinningDescription.Usage = D3D11_USAGE_DEFAULT;
        skinningDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        SkinningConstants disabledSkinning{};
        D3D11_SUBRESOURCE_DATA skinningInitialData{};
        skinningInitialData.pSysMem = &disabledSkinning;
        if (!m_core.CreateBuffer(skinningDescription, &skinningInitialData, &m_skinningConstantBuffer)) return false;

        D3D11_SAMPLER_DESC samplerDescription{};
        samplerDescription.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        samplerDescription.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        samplerDescription.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        samplerDescription.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        samplerDescription.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(m_core.Device()->CreateSamplerState(&samplerDescription, &m_materialSampler))) return false;

        std::array<Vertex, 84> gridVertices{};
        std::size_t gridIndex = 0;
        for (int line = -10; line <= 10; ++line)
        {
            const float offset = static_cast<float>(line);
            const XMFLOAT3 xColor = line == 0 ? XMFLOAT3{0.85f, 0.25f, 0.22f} : XMFLOAT3{0.24f, 0.29f, 0.36f};
            const XMFLOAT3 zColor = line == 0 ? XMFLOAT3{0.20f, 0.48f, 0.90f} : XMFLOAT3{0.24f, 0.29f, 0.36f};
            gridVertices[gridIndex++] = {{-10.0f, -1.05f, offset}, xColor, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}};
            gridVertices[gridIndex++] = {{ 10.0f, -1.05f, offset}, xColor, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}};
            gridVertices[gridIndex++] = {{offset, -1.05f, -10.0f}, zColor, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}};
            gridVertices[gridIndex++] = {{offset, -1.05f,  10.0f}, zColor, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}};
        }
        D3D11_BUFFER_DESC gridDescription{};
        gridDescription.ByteWidth = sizeof(gridVertices);
        gridDescription.Usage = D3D11_USAGE_DEFAULT;
        gridDescription.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        D3D11_SUBRESOURCE_DATA gridData{};
        gridData.pSysMem = gridVertices.data();
        if (!m_core.CreateBuffer(gridDescription, &gridData, &m_gridVertexBuffer)) return false;
        m_gridVertexCount = static_cast<UINT>(gridVertices.size());
        m_initialized = true;
        return true;
    }

void D3D11SceneRenderer::ReleaseDeviceResources() noexcept
{
    std::lock_guard lock(m_resourceMutex);
    m_gpuModels.clear();
    m_gpuMaterials.clear();
    m_gpuTextureAssets.clear();
    m_gpuTextures.clear();
    m_previewIndexBuffer.Reset();
    m_previewVertexBuffer.Reset();
    m_previewIndexCount = 0;
    m_materialSampler.Reset();
    m_skinningConstantBuffer.Reset();
    m_materialBuffer.Reset();
    m_constantBuffer.Reset();
    m_gridVertexBuffer.Reset();
    m_inputLayout.Reset();
    m_pixelShader.Reset();
    m_vertexShader.Reset();
    m_initialized = false;
}

bool D3D11SceneRenderer::RestoreDeviceResources() noexcept
{
    if (!Initialize()) return false;

    decltype(m_textureAssets) textures;
    decltype(m_materialAssets) materials;
    decltype(m_modelAssets) models;
    std::shared_ptr<const Project::MeshAsset> preview;
    try
    {
        std::lock_guard lock(m_resourceMutex);
        textures = m_textureAssets;
        materials = m_materialAssets;
        models = m_modelAssets;
        preview = m_previewMesh;
    }
    catch (...) { return false; }

    for (const auto& [guid, texture] : textures)
        if (!SetTextureAsset(guid, texture)) return false;
    for (const auto& [guid, material] : materials)
        if (!SetMaterialAsset(guid, material)) return false;
    for (const auto& [guid, model] : models)
        if (!SetModelAsset(guid, model)) return false;
    return !preview || SetPreviewMesh(std::move(preview));
}

bool D3D11SceneRenderer::SetPreviewMesh(std::shared_ptr<const Project::MeshAsset> mesh) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        if (!mesh)
        {
            m_previewMesh.reset();
            m_previewVertexBuffer.Reset();
            m_previewIndexBuffer.Reset();
            m_previewIndexCount = 0;
            return true;
        }
        if (!m_core.Device())
        {
            m_previewMesh = std::move(mesh);
            m_previewVertexBuffer.Reset();
            m_previewIndexBuffer.Reset();
            m_previewIndexCount = 0;
            return true;
        }
        GPUModelResource replacement;
        if (!UploadModel(*mesh, replacement)) return false;
        m_previewMesh = std::move(mesh);
        m_previewVertexBuffer = std::move(replacement.vertexBuffer);
        m_previewIndexBuffer = std::move(replacement.indexBuffer);
        m_previewIndexCount = replacement.indexCount;
        return true;
    }

bool D3D11SceneRenderer::UploadPreviewMesh() noexcept
    {
        if (!m_previewMesh) return false;
        GPUModelResource resource;
        if (!UploadModel(*m_previewMesh, resource)) return false;
        m_previewVertexBuffer = std::move(resource.vertexBuffer);
        m_previewIndexBuffer = std::move(resource.indexBuffer);
        m_previewIndexCount = resource.indexCount;
        return true;
    }

bool D3D11SceneRenderer::SetModelAsset(const std::string& assetGuid,
        std::shared_ptr<const Project::MeshAsset> mesh) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        if (assetGuid.empty() || !mesh) return false;
        const auto existingSkinning = m_skinningBindings.find(assetGuid);
        if (existingSkinning != m_skinningBindings.end() &&
            existingSkinning->second.influences.size() != mesh->vertices.size()) return false;
        if (!m_core.Device())
        {
            try { m_modelAssets.insert_or_assign(assetGuid, std::move(mesh)); }
            catch (...) { return false; }
            m_gpuModels.erase(assetGuid);
            return true;
        }
        GPUModelResource replacement;
        if (!UploadModel(*mesh, replacement)) return false;
        try
        {
            m_modelAssets.insert_or_assign(assetGuid, mesh);
            m_gpuModels.insert_or_assign(assetGuid, std::move(replacement));
            if (existingSkinning != m_skinningBindings.end() &&
                !ApplySkinningBinding(assetGuid, existingSkinning->second)) return false;
        }
        catch (...) { return false; }
        return true;
    }

bool D3D11SceneRenderer::SetMaterialAsset(const std::string& guid,
        std::shared_ptr<const Project::MaterialDefinition> material) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        if (guid.empty() || !material) return false;
        if (!m_core.Device())
        {
            try
            {
                m_materialAssets.insert_or_assign(guid, material);
                if (material->diffuseTextureAssetId.empty()) m_materialTextureAssetIds.erase(guid);
                else m_materialTextureAssetIds.insert_or_assign(guid, material->diffuseTextureAssetId);
            }
            catch (...) { return false; }
            m_gpuMaterials.erase(guid);
            return true;
        }
        GPUModelResource::Batch replacement;
        replacement.diffuse[0] = material->diffuseColor[0];
        replacement.diffuse[1] = material->diffuseColor[1];
        replacement.diffuse[2] = material->diffuseColor[2];
        replacement.diffuse[3] = material->opacity;
        const auto texture = m_gpuTextureAssets.find(material->diffuseTextureAssetId);
        if (texture != m_gpuTextureAssets.end()) replacement.texture = texture->second;
        try
        {
            auto updatedTextureIds = m_materialTextureAssetIds;
            if (material->diffuseTextureAssetId.empty()) updatedTextureIds.erase(guid);
            else updatedTextureIds.insert_or_assign(guid, material->diffuseTextureAssetId);
            m_materialAssets.insert_or_assign(guid, material);
            m_gpuMaterials.insert_or_assign(guid, std::move(replacement));
            m_materialTextureAssetIds.swap(updatedTextureIds);
            const auto current = m_gpuMaterials.find(guid);
            for (auto& [modelId, model] : m_gpuModels)
            {
                (void)modelId;
                for (auto& batch : model.batches)
                {
                    if (batch.materialAssetId != guid) continue;
                    std::copy(std::begin(current->second.diffuse),
                        std::end(current->second.diffuse), std::begin(batch.diffuse));
                    batch.texture = current->second.texture;
                }
            }
            return true;
        }
        catch (...) { return false; }
    }

    bool D3D11SceneRenderer::SetTextureAsset(const std::string& guid,
        std::shared_ptr<const Project::TextureAsset> texture) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        if (guid.empty() || !texture || !texture->width || !texture->height ||
            texture->width > (std::numeric_limits<UINT>::max)() / 4U) return false;
        const auto width = static_cast<std::size_t>(texture->width);
        const auto height = static_cast<std::size_t>(texture->height);
        if (height > (std::numeric_limits<std::size_t>::max)() / width / 4U ||
            texture->rgba8.size() != width * height * 4U) return false;
        try { m_textureAssets.insert_or_assign(guid, texture); }
        catch (...) { return false; }
        if (!m_core.Device()) return true;

        // Reimporting an asset under the same GUID must replace its GPU view.
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = texture->width; desc.Height = texture->height;
        desc.MipLevels = 1; desc.ArraySize = 1; desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1; desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{};
        data.pSysMem = texture->rgba8.data(); data.SysMemPitch = texture->width * 4U;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> gpuTexture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
        if (!m_core.CreateTexture2D(desc, &data, &gpuTexture) ||
            !m_core.CreateShaderResourceView(gpuTexture.Get(), nullptr, &view)) return false;
        try { m_gpuTextureAssets.insert_or_assign(guid, std::move(view)); }
        catch (...) { return false; }

        const auto textureView = m_gpuTextureAssets.find(guid);
        if (textureView == m_gpuTextureAssets.end()) return false;
        for (const auto& [materialId, textureId] : m_materialTextureAssetIds)
        {
            if (textureId != guid) continue;
            const auto material = m_gpuMaterials.find(materialId);
            if (material != m_gpuMaterials.end()) material->second.texture = textureView->second;
        }
        for (auto& [modelId, model] : m_gpuModels)
        {
            (void)modelId;
            for (auto& batch : model.batches)
            {
                if (!batch.materialAssetId.empty())
                {
                    const auto material = m_gpuMaterials.find(batch.materialAssetId);
                    if (material != m_gpuMaterials.end())
                    {
                        std::copy(std::begin(material->second.diffuse),
                            std::end(material->second.diffuse), std::begin(batch.diffuse));
                        batch.texture = material->second.texture;
                    }
                    else if (batch.textureAssetId == guid) batch.texture = textureView->second;
                }
                else if (batch.textureAssetId == guid) batch.texture = textureView->second;
            }
        }
        return true;
    }

    void D3D11SceneRenderer::RemoveModelAsset(const std::string& assetGuid) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        m_gpuModels.erase(assetGuid);
        m_skinningBindings.erase(assetGuid);
        m_modelAssets.erase(assetGuid);
    }
    bool D3D11SceneRenderer::SetSkinningData(const std::string& id,
        std::vector<SkinningInfluence> influences,
        std::vector<std::array<float, 16>> inverseBind,
        std::vector<std::array<float, 16>> pose) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        const auto mesh = m_modelAssets.find(id);
        if (id.empty() || mesh == m_modelAssets.end() ||
            !SkinningPass::ValidateInfluences(mesh->second->vertices.size(), influences, inverseBind.size()))
            return false;
        SkinningBinding binding;
        binding.influences = std::move(influences);
        binding.inverseBindMatrices = std::move(inverseBind);
        binding.jointGlobalPose = std::move(pose);
        if (!SkinningPass::BuildBonePalette(binding.inverseBindMatrices,
                binding.jointGlobalPose, binding.bonePalette)) return false;
        try
        {
            if (m_core.Device() && m_gpuModels.find(id) != m_gpuModels.end() &&
                !ApplySkinningBinding(id, binding)) return false;
            m_skinningBindings.insert_or_assign(id, std::move(binding));
            return true;
        }
        catch (...) { return false; }
    }

    bool D3D11SceneRenderer::SetSkinningPose(const std::string& id,
        const std::vector<std::array<float, 16>>& pose) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        const auto found = m_skinningBindings.find(id);
        if (found == m_skinningBindings.end()) return false;
        SkinningBinding replacement;
        try { replacement = found->second; replacement.jointGlobalPose = pose; }
        catch (...) { return false; }
        if (!SkinningPass::BuildBonePalette(replacement.inverseBindMatrices,
                replacement.jointGlobalPose, replacement.bonePalette)) return false;
        if (m_core.Device() && m_gpuModels.find(id) != m_gpuModels.end() &&
            !ApplySkinningBinding(id, replacement)) return false;
        try { found->second = std::move(replacement); return true; }
        catch (...) { return false; }
    }

    bool D3D11SceneRenderer::ApplySkinningBinding(
        const std::string& id, const SkinningBinding& binding) noexcept
    {
        const auto model = m_gpuModels.find(id);
        const auto mesh = m_modelAssets.find(id);
        if (model == m_gpuModels.end() || mesh == m_modelAssets.end() ||
            !model->second.vertexBuffer || !m_core.Context() ||
            model->second.baseSkinningVertices.size() != mesh->second->vertices.size() ||
            binding.influences.size() != mesh->second->vertices.size()) return false;
        try
        {
            const bool useGpu = binding.bonePalette.size() <= SkinningPass::MaxGpuBoneCount;
            std::vector<SkinningVertex> cpuVertices;
            if (!useGpu && !SkinningPass::SkinCpu(model->second.baseSkinningVertices,
                    binding.influences, binding.bonePalette, cpuVertices)) return false;
            std::vector<Vertex> vertices;
            vertices.reserve(mesh->second->vertices.size());
            for (std::size_t i = 0; i < mesh->second->vertices.size(); ++i)
            {
                const auto& source = useGpu ? model->second.baseSkinningVertices[i] : cpuVertices[i];
                const auto& influence = binding.influences[i];
                Vertex vertex{};
                vertex.position = XMFLOAT3(source.position[0], source.position[1], source.position[2]);
                vertex.color = XMFLOAT3(1, 1, 1);
                vertex.normal = XMFLOAT3(source.normal[0], source.normal[1], source.normal[2]);
                vertex.tangent = XMFLOAT4(source.tangent[0], source.tangent[1], source.tangent[2], source.tangent[3]);
                vertex.texcoord = XMFLOAT2(mesh->second->vertices[i].texcoord[0], mesh->second->vertices[i].texcoord[1]);
                if (useGpu) for (std::size_t slot = 0; slot < 4; ++slot)
                {
                    vertex.jointIndices[slot] = influence.joints[slot];
                    vertex.jointWeights[slot] = influence.weights[slot];
                }
                vertices.push_back(vertex);
            }
            m_core.Context()->UpdateSubresource(model->second.vertexBuffer.Get(), 0, nullptr, vertices.data(), 0, 0);
            model->second.bonePalette = binding.bonePalette;
            model->second.gpuSkinningEnabled = useGpu;
            return true;
        }
        catch (...) { return false; }
    }

    void D3D11SceneRenderer::RemoveSkinningData(const std::string& id) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        m_skinningBindings.erase(id);
        const auto model = m_gpuModels.find(id);
        const auto mesh = m_modelAssets.find(id);
        if (model == m_gpuModels.end() || mesh == m_modelAssets.end() || !m_core.Context()) return;
        GPUModelResource replacement;
        if (UploadModel(*mesh->second, replacement)) model->second = std::move(replacement);
    }


    void D3D11SceneRenderer::RemoveMaterialAsset(const std::string& guid) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        m_gpuMaterials.erase(guid);
        m_materialAssets.erase(guid);
        m_materialTextureAssetIds.erase(guid);
        for (auto& [modelId, model] : m_gpuModels)
        {
            (void)modelId;
            for (auto& batch : model.batches)
                if (batch.materialAssetId == guid)
                {
                    {
                        batch.materialAssetId.clear();
                        batch.diffuse[0] = batch.diffuse[1] = batch.diffuse[2] = batch.diffuse[3] = 1.0f;
                        batch.texture.Reset();
                        const auto texture = m_gpuTextureAssets.find(batch.textureAssetId);
                        if (texture != m_gpuTextureAssets.end()) batch.texture = texture->second;
                    }
                }
        }
    }

    void D3D11SceneRenderer::RemoveTextureAsset(const std::string& guid) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        m_gpuTextureAssets.erase(guid);
        m_textureAssets.erase(guid);
        for (auto& [materialId, material] : m_gpuMaterials)
        {
            const auto textureId = m_materialTextureAssetIds.find(materialId);
            if (textureId != m_materialTextureAssetIds.end() && textureId->second == guid)
                material.texture.Reset();
        }
        for (auto& [modelId, model] : m_gpuModels)
        {
            (void)modelId;
            for (auto& batch : model.batches)
                if (batch.textureAssetId == guid) batch.texture.Reset();
        }
    }

void D3D11SceneRenderer::ClearModelAssets() noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        m_gpuModels.clear();
        m_skinningBindings.clear();
        m_gpuMaterials.clear();
        m_gpuTextureAssets.clear();
        m_modelAssets.clear();
        m_materialAssets.clear();
        m_textureAssets.clear();
        m_materialTextureAssetIds.clear();
        m_gpuTextures.clear();
    }

bool D3D11SceneRenderer::UploadModel(const Project::MeshAsset& mesh, GPUModelResource& output) noexcept
    {
        if (m_core.Device() == nullptr || mesh.vertices.empty() || mesh.indices.empty()) return false;
        const auto vertexBytes = mesh.vertices.size() * sizeof(Vertex);
        const auto indexBytes = mesh.indices.size() * sizeof(std::uint32_t);
        if (vertexBytes > (std::numeric_limits<UINT>::max)() ||
            indexBytes > (std::numeric_limits<UINT>::max)() ||
            mesh.indices.size() > (std::numeric_limits<UINT>::max)()) return false;

        output.hasLocalBounds = false;
        Scene::RenderBounds localBounds{};
        localBounds.minimum.fill((std::numeric_limits<float>::max)());
        localBounds.maximum.fill((std::numeric_limits<float>::lowest)());
        bool validBounds = true;
        for (const auto& vertex : mesh.vertices)
        {
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                const float value = vertex.position[axis];
                if (!std::isfinite(value)) { validBounds = false; break; }
                localBounds.minimum[axis] = (std::min)(localBounds.minimum[axis], value);
                localBounds.maximum[axis] = (std::max)(localBounds.maximum[axis], value);
            }
            if (!validBounds) break;
        }
        if (validBounds)
        {
            output.localBounds = localBounds;
            output.hasLocalBounds = true;
        }

        try
        {
            // GPU upload is a lossless representation step: mesh coordinates are
            // asset data, not preview-camera input. Keep the imported local-space
            // positions intact and let entity transforms / preview cameras decide
            // how large the model appears on screen.
            for (const auto index : mesh.indices)
                if (index >= mesh.vertices.size()) return false;

            // Tangents are derived from the indexed position/UV triangles because
            // the import contract currently stores positions, normals and UVs only.
            // Accumulating both tangent directions preserves mirrored-UV handedness.
            std::vector<XMFLOAT3> tangentSums(mesh.vertices.size(), XMFLOAT3{});
            std::vector<XMFLOAT3> bitangentSums(mesh.vertices.size(), XMFLOAT3{});
            const auto addVector = [](XMFLOAT3& target, FXMVECTOR value)
            {
                XMVECTOR sum = XMVectorAdd(XMLoadFloat3(&target), value);
                XMStoreFloat3(&target, sum);
            };
            for (std::size_t triangle = 0; triangle + 2 < mesh.indices.size(); triangle += 3)
            {
                const auto i0 = mesh.indices[triangle];
                const auto i1 = mesh.indices[triangle + 1];
                const auto i2 = mesh.indices[triangle + 2];
                const auto& v0 = mesh.vertices[i0];
                const auto& v1 = mesh.vertices[i1];
                const auto& v2 = mesh.vertices[i2];
                const XMVECTOR p0 = XMVectorSet(v0.position[0], v0.position[1], v0.position[2], 0.0f);
                const XMVECTOR p1 = XMVectorSet(v1.position[0], v1.position[1], v1.position[2], 0.0f);
                const XMVECTOR p2 = XMVectorSet(v2.position[0], v2.position[1], v2.position[2], 0.0f);
                const XMVECTOR edge1 = XMVectorSubtract(p1, p0);
                const XMVECTOR edge2 = XMVectorSubtract(p2, p0);
                const float du1 = v1.texcoord[0] - v0.texcoord[0];
                const float dv1 = v1.texcoord[1] - v0.texcoord[1];
                const float du2 = v2.texcoord[0] - v0.texcoord[0];
                const float dv2 = v2.texcoord[1] - v0.texcoord[1];
                const float determinant = du1 * dv2 - du2 * dv1;
                if (std::abs(determinant) <= 1.0e-8f) continue;
                const float reciprocal = 1.0f / determinant;
                const XMVECTOR tangent = XMVectorScale(
                    XMVectorSubtract(XMVectorScale(edge1, dv2), XMVectorScale(edge2, dv1)), reciprocal);
                const XMVECTOR bitangent = XMVectorScale(
                    XMVectorSubtract(XMVectorScale(edge2, du1), XMVectorScale(edge1, du2)), reciprocal);
                addVector(tangentSums[i0], tangent); addVector(tangentSums[i1], tangent); addVector(tangentSums[i2], tangent);
                addVector(bitangentSums[i0], bitangent); addVector(bitangentSums[i1], bitangent); addVector(bitangentSums[i2], bitangent);
            }

            std::vector<Vertex> vertices;
            vertices.reserve(mesh.vertices.size());
            for (std::size_t index = 0; index < mesh.vertices.size(); ++index)
            {
                const auto& source = mesh.vertices[index];
                XMVECTOR normal = XMVectorSet(source.normal[0], source.normal[1], source.normal[2], 0.0f);
                if (XMVectorGetX(XMVector3LengthSq(normal)) <= 1.0e-12f)
                    normal = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
                else normal = XMVector3Normalize(normal);

                XMVECTOR tangent = XMLoadFloat3(&tangentSums[index]);
                tangent = XMVectorSubtract(tangent, XMVectorScale(normal, XMVectorGetX(XMVector3Dot(normal, tangent))));
                if (XMVectorGetX(XMVector3LengthSq(tangent)) <= 1.0e-12f)
                {
                    const XMVECTOR referenceAxis = std::abs(XMVectorGetY(normal)) < 0.9f
                        ? XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f)
                        : XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);
                    tangent = XMVector3Cross(referenceAxis, normal);
                }
                tangent = XMVector3Normalize(tangent);
                const XMVECTOR bitangent = XMVector3Cross(normal, tangent);
                const float handedness = XMVectorGetX(XMVector3Dot(bitangent, XMLoadFloat3(&bitangentSums[index]))) < 0.0f
                    ? -1.0f : 1.0f;
                XMFLOAT3 normalizedNormal{};
                XMFLOAT3 normalizedTangent{};
                XMStoreFloat3(&normalizedNormal, normal);
                XMStoreFloat3(&normalizedTangent, tangent);
                vertices.push_back({
                    {source.position[0], source.position[1], source.position[2]},
                    {1.0f, 1.0f, 1.0f},
                    normalizedNormal,
                    {normalizedTangent.x, normalizedTangent.y, normalizedTangent.z, handedness},
                    {source.texcoord[0], source.texcoord[1]}
                });
            }

            D3D11_BUFFER_DESC vertexDescription{};
            vertexDescription.ByteWidth = static_cast<UINT>(vertexBytes);
            vertexDescription.Usage = D3D11_USAGE_DEFAULT;
            vertexDescription.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vertexData{};
            vertexData.pSysMem = vertices.data();
            ComPtr<ID3D11Buffer> vertexBuffer;
            if (!m_core.CreateBuffer(vertexDescription, &vertexData, &vertexBuffer)) return false;

            D3D11_BUFFER_DESC indexDescription{};
            indexDescription.ByteWidth = static_cast<UINT>(indexBytes);
            indexDescription.Usage = D3D11_USAGE_DEFAULT;
            indexDescription.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA indexData{};
            indexData.pSysMem = mesh.indices.data();
            ComPtr<ID3D11Buffer> indexBuffer;
            if (!m_core.CreateBuffer(indexDescription, &indexData, &indexBuffer)) return false;

            output.baseSkinningVertices.clear();
            output.baseSkinningVertices.reserve(vertices.size());
            for (const auto& vertex : vertices)
            {
                SkinningVertex base{};
                base.position = {vertex.position.x, vertex.position.y, vertex.position.z};
                base.normal = {vertex.normal.x, vertex.normal.y, vertex.normal.z};
                base.tangent = {vertex.tangent.x, vertex.tangent.y, vertex.tangent.z, vertex.tangent.w};
                output.baseSkinningVertices.push_back(base);
            }
            output.vertexBuffer = std::move(vertexBuffer);
            output.indexBuffer = std::move(indexBuffer);
            output.indexCount = static_cast<UINT>(mesh.indices.size());
            output.batches.clear();
            for (const auto& range : mesh.materialRanges)
            {
                GPUModelResource::Batch batch;
                batch.firstIndex = range.firstIndex;
                batch.indexCount = range.indexCount;
                const auto material = std::find_if(mesh.materials.begin(), mesh.materials.end(),
                    [&](const Project::MaterialDefinition& value) { return value.name == range.materialName; });
                if (material != mesh.materials.end())
                {
                    batch.materialAssetId = material->materialAssetId.empty() ? std::string{} :
                        (material->materialAssetVariant.empty() ? material->materialAssetId
                            : material->materialAssetId + '#' + material->materialAssetVariant);
                    batch.textureAssetId = material->diffuseTextureAssetId;
                    batch.diffuse[0] = material->diffuseColor[0];
                    batch.diffuse[1] = material->diffuseColor[1];
                    batch.diffuse[2] = material->diffuseColor[2];
                    batch.diffuse[3] = material->opacity;

                    if (!batch.materialAssetId.empty())
                    {
                        const auto materialAsset = m_gpuMaterials.find(batch.materialAssetId);
                        if (materialAsset != m_gpuMaterials.end())
                        {
                            std::copy(std::begin(materialAsset->second.diffuse),
                                std::end(materialAsset->second.diffuse), std::begin(batch.diffuse));
                            batch.texture = materialAsset->second.texture;
                        }
                    }
                    if (!batch.textureAssetId.empty())
                    {
                        const auto textureAsset = m_gpuTextureAssets.find(batch.textureAssetId);
                        if (textureAsset != m_gpuTextureAssets.end()) batch.texture = textureAsset->second;
                    }

                    // Embedded Interchange textures are already decoded by the importer.
                    // External files are never decoded here; they arrive through texture assets.
                    if (material->embeddedDiffuseTexture &&
                        material->embeddedDiffuseTexture->width > 0 &&
                        material->embeddedDiffuseTexture->height > 0)
                    {
                        const auto textureKey = std::wstring(L"embedded:") +
                            std::to_wstring(reinterpret_cast<std::uintptr_t>(material->embeddedDiffuseTexture.get()));
                        auto cachedTexture = m_gpuTextures.find(textureKey);
                        if (cachedTexture == m_gpuTextures.end())
                        {
                            const auto& texture = material->embeddedDiffuseTexture;
                            D3D11_TEXTURE2D_DESC textureDescription{};
                            textureDescription.Width = texture->width;
                            textureDescription.Height = texture->height;
                            textureDescription.MipLevels = 1;
                            textureDescription.ArraySize = 1;
                            textureDescription.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                            textureDescription.SampleDesc.Count = 1;
                            textureDescription.Usage = D3D11_USAGE_DEFAULT;
                            textureDescription.BindFlags = D3D11_BIND_SHADER_RESOURCE;
                            D3D11_SUBRESOURCE_DATA textureData{};
                            textureData.pSysMem = texture->rgba8.data();
                            textureData.SysMemPitch = texture->width * 4;
                            ComPtr<ID3D11Texture2D> gpuTexture;
                            ComPtr<ID3D11ShaderResourceView> textureView;
                            if (m_core.CreateTexture2D(textureDescription, &textureData, &gpuTexture) &&
                                m_core.CreateShaderResourceView(gpuTexture.Get(), nullptr, &textureView))
                                cachedTexture = m_gpuTextures.emplace(textureKey, std::move(textureView)).first;
                        }
                        if (cachedTexture != m_gpuTextures.end()) batch.texture = cachedTexture->second;
                    }
                }
                if (batch.indexCount > 0) output.batches.push_back(std::move(batch));
            }
            if (output.batches.empty()) output.batches.push_back({0, output.indexCount});
            return true;
        }
        catch (...) { return false; }
    }

void D3D11SceneRenderer::RenderScene(const Scene::Scene* scene,
        const XMMATRIX& view, const XMMATRIX& projection, const bool editorModelingActive,
        const float fallbackRotation) noexcept
    {
        std::lock_guard lock(m_resourceMutex);
        if (!m_core.Context()) return;
        constexpr UINT stride = sizeof(Vertex);
        constexpr UINT offset = 0;
        ID3D11Buffer* constantBuffer = m_constantBuffer.Get();
        ID3D11Buffer* gridBuffer = m_gridVertexBuffer.Get();
        m_core.Context()->IASetInputLayout(m_inputLayout.Get());
        m_core.Context()->VSSetShader(m_vertexShader.Get(), nullptr, 0);
        m_core.Context()->VSSetConstantBuffers(0, 1, &constantBuffer);
        ID3D11Buffer* initialSkinningBuffer = m_skinningConstantBuffer.Get();
        m_core.Context()->VSSetConstantBuffers(2, 1, &initialSkinningBuffer);
        m_core.Context()->PSSetShader(m_pixelShader.Get(), nullptr, 0);

        m_core.Context()->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
        m_core.Context()->IASetVertexBuffers(0, 1, &gridBuffer, &stride, &offset);
        m_core.Context()->IASetIndexBuffer(nullptr, DXGI_FORMAT_R16_UINT, 0);
        const XMVECTOR cameraPositionVector = XMVector3TransformCoord(
            XMVectorZero(), XMMatrixInverse(nullptr, view));
        XMFLOAT4 cameraPosition{};
        XMStoreFloat4(&cameraPosition, cameraPositionVector);
        const MatrixConstants gridConstants{
            XMMatrixTranspose(XMMatrixIdentity()),
            XMMatrixTranspose(view * projection),
            XMMatrixIdentity(),
            cameraPosition
        };
        m_core.Context()->UpdateSubresource(m_constantBuffer.Get(), 0, nullptr, &gridConstants, 0, 0);
        MaterialConstants gridMaterial{};
        gridMaterial.diffuseColor = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);
        gridMaterial.hasTexture = 0;
        m_core.Context()->UpdateSubresource(m_materialBuffer.Get(), 0, nullptr, &gridMaterial, 0, 0);
        ID3D11Buffer* gridMaterialBuffer = m_materialBuffer.Get();
        m_core.Context()->PSSetConstantBuffers(1, 1, &gridMaterialBuffer);
        ID3D11ShaderResourceView* noGridTexture = nullptr;
        m_core.Context()->PSSetShaderResources(0, 1, &noGridTexture);
        ID3D11SamplerState* gridSampler = m_materialSampler.Get();
        m_core.Context()->PSSetSamplers(0, 1, &gridSampler);
        m_core.Context()->Draw(m_gridVertexCount, 0);

        if (editorModelingActive && m_previewMesh && !m_previewVertexBuffer)
            (void)UploadPreviewMesh();
        m_core.Context()->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        const auto drawEntity = [&](const Scene::TransformComponent& transform, const Runtime::RuntimeTransformComponent* runtimeTransform,
            ID3D11Buffer* entityVertexBuffer, ID3D11Buffer* entityIndexBuffer,
            const UINT entityIndexCount, const DXGI_FORMAT indexFormat, const GPUModelResource* modelResource,
            const GPUModelResource::Batch* materialOverride, ID3D11ShaderResourceView* textureOverride)
        {
            XMMATRIX world;
            if (runtimeTransform && runtimeTransform->valid)
            {
                const auto& m = runtimeTransform->world.matrix;
                world = XMMatrixTranspose(XMMatrixSet(m[0],m[1],m[2],m[3],m[4],m[5],m[6],m[7],m[8],m[9],m[10],m[11],m[12],m[13],m[14],m[15]));
            }
            else
            {
                const XMMATRIX scale = XMMatrixScaling(transform.scale[0], transform.scale[1], transform.scale[2]);
                const XMMATRIX rotation = XMMatrixRotationRollPitchYaw(transform.rotation[0], transform.rotation[1], transform.rotation[2]);
                const XMMATRIX translation = XMMatrixTranslation(transform.position[0], transform.position[1], transform.position[2]);
                world = scale * rotation * translation;
            }
            const XMVECTOR determinant = XMMatrixDeterminant(world);
            const float determinantValue = XMVectorGetX(determinant);
            // HLSL constant-buffer matrices are column-major by default. Supplying
            // inverse(world) makes the shader see transpose(inverse(world)), the
            // correct normal transform for its row-vector mul(normal, matrix).
            const XMMATRIX normalMatrix = std::isfinite(determinantValue) &&
                std::abs(determinantValue) > 1.0e-8f
                ? XMMatrixInverse(nullptr, world)
                : XMMatrixIdentity();
            const MatrixConstants constants{
                XMMatrixTranspose(world),
                XMMatrixTranspose(world * view * projection),
                normalMatrix,
                cameraPosition
            };
            m_core.Context()->IASetVertexBuffers(0, 1, &entityVertexBuffer, &stride, &offset);
            m_core.Context()->IASetIndexBuffer(entityIndexBuffer, indexFormat, 0);
            SkinningConstants skinConstants{};
            if (modelResource && modelResource->gpuSkinningEnabled &&
                modelResource->bonePalette.size() <= SkinningPass::MaxGpuBoneCount)
            {
                skinConstants.enabled = 1;
                for (std::size_t joint = 0; joint < modelResource->bonePalette.size(); ++joint)
                {
                    XMFLOAT4X4 sourcePalette{};
                    std::memcpy(&sourcePalette, modelResource->bonePalette[joint].data(), sizeof(sourcePalette));
                    XMStoreFloat4x4(&skinConstants.bonePalette[joint],
                        XMMatrixTranspose(XMLoadFloat4x4(&sourcePalette)));
                }
            }
            m_core.Context()->UpdateSubresource(m_skinningConstantBuffer.Get(), 0, nullptr, &skinConstants, 0, 0);
            ID3D11Buffer* activeSkinningBuffer = m_skinningConstantBuffer.Get();
            m_core.Context()->VSSetConstantBuffers(2, 1, &activeSkinningBuffer);
            m_core.Context()->UpdateSubresource(m_constantBuffer.Get(), 0, nullptr, &constants, 0, 0);
            const auto drawBatch = [&](const UINT firstIndex, const UINT count, const float* diffuse,
                ID3D11ShaderResourceView* texture)
            {
                MaterialConstants material{};
                material.diffuseColor = XMFLOAT4(diffuse[0], diffuse[1], diffuse[2], diffuse[3]);
                material.hasTexture = texture ? 1U : 0U;
                m_core.Context()->UpdateSubresource(m_materialBuffer.Get(), 0, nullptr, &material, 0, 0);
                ID3D11Buffer* materialBuffer = m_materialBuffer.Get();
                m_core.Context()->PSSetConstantBuffers(1, 1, &materialBuffer);
                ID3D11ShaderResourceView* textureView = texture;
                m_core.Context()->PSSetShaderResources(0, 1, &textureView);
                ID3D11SamplerState* sampler = m_materialSampler.Get();
                m_core.Context()->PSSetSamplers(0, 1, &sampler);
                m_core.Context()->DrawIndexed(count, firstIndex, 0);
            };
            if (materialOverride || textureOverride)
            {
                constexpr float white[]{1, 1, 1, 1};
                const float* diffuse = materialOverride ? materialOverride->diffuse : white;
                ID3D11ShaderResourceView* texture = textureOverride ? textureOverride
                    : (materialOverride ? materialOverride->texture.Get() : nullptr);
                drawBatch(0, entityIndexCount, diffuse, texture);
            }
            else if (modelResource && !modelResource->batches.empty())
            {
                for (const auto& batch : modelResource->batches)
                    drawBatch(batch.firstIndex, batch.indexCount, batch.diffuse, batch.texture.Get());
            }
            else
            {
                constexpr float white[]{1, 1, 1, 1};
                drawBatch(0, entityIndexCount, white, nullptr);
            }
        };

        std::unordered_set<Scene::EntityId> visibleEntityIds;
        if (scene && !editorModelingActive)
        {
            RenderItemBatch renderItems;
            const auto appendItem = [&](const Scene::Entity& entity)
            {
                const auto* transform = scene->world.GetComponent<Scene::TransformComponent>(entity.id);
                const auto* model = scene->world.GetComponent<Scene::ModelComponent>(entity.id);
                if (!transform || !model || model->assetGuid.empty()) return;

                const auto* runtimeTransform = scene->world.GetComponent<Runtime::RuntimeTransformComponent>(entity.id);
                XMMATRIX world;
                if (runtimeTransform && runtimeTransform->valid)
                {
                    const auto& matrix = runtimeTransform->world.matrix;
                    world = XMMatrixTranspose(XMMatrixSet(matrix[0],matrix[1],matrix[2],matrix[3],
                        matrix[4],matrix[5],matrix[6],matrix[7],matrix[8],matrix[9],matrix[10],matrix[11],
                        matrix[12],matrix[13],matrix[14],matrix[15]));
                }
                else
                {
                    world = XMMatrixScaling(transform->scale[0], transform->scale[1], transform->scale[2]) *
                        XMMatrixRotationRollPitchYaw(transform->rotation[0], transform->rotation[1], transform->rotation[2]) *
                        XMMatrixTranslation(transform->position[0], transform->position[1], transform->position[2]);
                }

                RenderItem item;
                item.entity.id = entity.id;
                XMFLOAT4X4 worldStorage{};
                XMStoreFloat4x4(&worldStorage, XMMatrixTranspose(world));
                std::memcpy(item.worldMatrix.data(), &worldStorage, sizeof(worldStorage));

                const auto resource = m_gpuModels.find(model->assetGuid);
                // Animated/skinned bounds need pose-aware expansion. Until that
                // exists, retain those objects rather than risk popping them.
                if (resource != m_gpuModels.end() && resource->second.hasLocalBounds &&
                    m_skinningBindings.find(model->assetGuid) == m_skinningBindings.end() &&
                    !resource->second.gpuSkinningEnabled)
                {
                    const auto worldBounds = FrustumCulling::TransformBounds(
                        resource->second.localBounds, item.worldMatrix);
                    if (worldBounds)
                    {
                        item.worldBounds = *worldBounds;
                        item.hasWorldBounds = true;
                    }
                }
                renderItems.items.push_back(std::move(item));
            };

            for (const auto& entity : scene->world.GetEntities())
                if (entity.enabled) appendItem(entity);

            XMFLOAT4X4 viewStorage{}, projectionStorage{};
            FrustumCulling::Matrix4 viewMatrix{}, projectionMatrix{};
            XMStoreFloat4x4(&viewStorage, XMMatrixTranspose(view));
            XMStoreFloat4x4(&projectionStorage, XMMatrixTranspose(projection));
            std::memcpy(viewMatrix.data(), &viewStorage, sizeof(viewStorage));
            std::memcpy(projectionMatrix.data(), &projectionStorage, sizeof(projectionStorage));
            const RenderItemBatch visibleItems = FrustumCulling::Cull(renderItems, viewMatrix, projectionMatrix);
            visibleEntityIds.reserve(visibleItems.items.size());
            for (const RenderItem& item : visibleItems.items)
                visibleEntityIds.insert(item.entity.id);
        }

        bool renderedEntity = false;
        if (scene && !editorModelingActive)
        {
            for (const auto& entity : scene->world.GetEntities())
            {
                if (!entity.enabled) continue;
                if (visibleEntityIds.find(entity.id) == visibleEntityIds.end()) continue;
                const auto* transform = scene->world.GetComponent<Scene::TransformComponent>(entity.id);
                if (!transform) continue;
                const auto* runtimeTransform = scene->world.GetComponent<Runtime::RuntimeTransformComponent>(entity.id);
                const auto* model = scene->world.GetComponent<Scene::ModelComponent>(entity.id);
                const auto* material = scene->world.GetComponent<Scene::MaterialComponent>(entity.id);
                const auto* texture = scene->world.GetComponent<Scene::TextureComponent>(entity.id);
                const auto materialIt = material ? m_gpuMaterials.find(material->assetGuid) : m_gpuMaterials.end();
                const auto textureIt = texture ? m_gpuTextureAssets.find(texture->assetGuid) : m_gpuTextureAssets.end();
                const auto* materialOverride = materialIt == m_gpuMaterials.end() ? nullptr : &materialIt->second;
                auto* textureOverride = textureIt == m_gpuTextureAssets.end() ? nullptr : textureIt->second.Get();
                if (model && !model->assetGuid.empty())
                {
                    const auto cachedModel = m_gpuModels.find(model->assetGuid);
                    if (cachedModel == m_gpuModels.end()) continue;
                    drawEntity(*transform, runtimeTransform, cachedModel->second.vertexBuffer.Get(), cachedModel->second.indexBuffer.Get(),
                        cachedModel->second.indexCount, DXGI_FORMAT_R32_UINT, &cachedModel->second, materialOverride, textureOverride);
                }
                else
                {
                    // A transform without a registered model is not renderable.
                    continue;
                }
                renderedEntity = true;
            }
        }
        if (editorModelingActive && !renderedEntity &&
            m_previewVertexBuffer && m_previewIndexBuffer && m_previewIndexCount > 0)
        {
            Scene::TransformComponent previewTransform{};
            previewTransform.rotation[1] = fallbackRotation;
            drawEntity(previewTransform, nullptr, m_previewVertexBuffer.Get(), m_previewIndexBuffer.Get(),
                m_previewIndexCount, DXGI_FORMAT_R32_UINT, nullptr, nullptr, nullptr);
        }
    }

void D3D11SceneRenderer::Render(const SceneRenderRequest& request) noexcept
{
    XMFLOAT4X4 viewStorage{};
    XMFLOAT4X4 projectionStorage{};
    static_assert(sizeof(viewStorage) == sizeof(request.viewMatrix));
    std::memcpy(&viewStorage, request.viewMatrix.data(), sizeof(viewStorage));
    std::memcpy(&projectionStorage, request.projectionMatrix.data(), sizeof(projectionStorage));
    RenderScene(request.scene, XMLoadFloat4x4(&viewStorage), XMLoadFloat4x4(&projectionStorage),
        request.editorModelingActive, request.fallbackRotation);
}
 void D3D11SceneRenderer::Shutdown() noexcept
 {
        if (m_deviceCallbackToken != 0)
        {
            m_core.UnregisterDeviceResourceCallbacks(m_deviceCallbackToken);
            m_deviceCallbackToken = 0;
        }
        std::lock_guard lock(m_resourceMutex);
        if (m_core.Context()) m_core.Context()->ClearState();
        m_gpuModels.clear(); m_skinningBindings.clear(); m_gpuMaterials.clear(); m_gpuTextureAssets.clear();
        m_modelAssets.clear(); m_materialAssets.clear(); m_textureAssets.clear();
        m_materialTextureAssetIds.clear(); m_gpuTextures.clear();
        m_previewIndexBuffer.Reset(); m_previewVertexBuffer.Reset(); m_previewMesh.reset(); m_previewIndexCount = 0;
        m_materialSampler.Reset(); m_skinningConstantBuffer.Reset(); m_materialBuffer.Reset(); m_constantBuffer.Reset();
        m_gridVertexBuffer.Reset();
        m_inputLayout.Reset(); m_pixelShader.Reset(); m_vertexShader.Reset();
        m_gridVertexCount = 0;
        m_initialized = false;
 }
}