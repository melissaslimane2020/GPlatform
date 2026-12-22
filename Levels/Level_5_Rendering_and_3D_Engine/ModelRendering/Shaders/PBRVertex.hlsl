// GPlatform Level 5 PBR vertex stage (Direct3D 11 / Shader Model 4.0).
// Input layout matches ModelRendering::Vertex in D3D11SceneRenderer.cpp.
// Matrices use row-vector multiplication to match the renderer's constant-buffer ABI.

cbuffer SceneConstants : register(b0)
{
    matrix World;
    matrix WorldViewProjection;
    matrix NormalMatrix;
    float4 CameraPosition;
};

struct VSInput
{
    float3 position : POSITION;
    float3 color : COLOR;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
    float2 uv : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_POSITION;
    float3 worldPosition : POSITION0;
    float3 color : COLOR;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
    float2 uv : TEXCOORD0;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;

    const float4 localPosition = float4(input.position, 1.0f);
    const float4 worldPosition = mul(localPosition, World);

    output.position = mul(localPosition, WorldViewProjection);
    output.worldPosition = worldPosition.xyz;
    output.color = input.color;

    // NormalMatrix is the inverse-transpose of World as observed by HLSL.
    // It preserves perpendicularity under non-uniform scale and shear.
    const float3 worldNormal = mul(input.normal, (float3x3)NormalMatrix);
    output.normal = normalize(worldNormal);

    // Tangents are directions, so use World with w=0, then re-orthogonalize
    // against the transformed normal to preserve a valid tangent frame.
    float3 worldTangent = mul(input.tangent.xyz, (float3x3)World);
    worldTangent -= output.normal * dot(worldTangent, output.normal);
    output.tangent.xyz = normalize(worldTangent);

    // A mirrored world transform reverses tangent-frame orientation.
    const float worldHandedness = determinant((float3x3)World) < 0.0f ? -1.0f : 1.0f;
    output.tangent.w = input.tangent.w * worldHandedness;
    output.uv = input.uv;

    return output;
}
