// GPlatform Level 5 PBR vertex stage (Direct3D 11 / Shader Model 4.0).
// Matrices use row-vector multiplication to match the renderer constant-buffer ABI.
cbuffer SceneConstants : register(b0) { matrix World; matrix WorldViewProjection; matrix NormalMatrix; float4 CameraPosition; };
cbuffer SkinningConstants : register(b2) { matrix BonePalette[64]; uint SkinningEnabled; float3 SkinningPadding; };
struct VSInput { float3 position:POSITION; float3 color:COLOR; float3 normal:NORMAL; float4 tangent:TANGENT; float2 uv:TEXCOORD0; uint4 joints:BLENDINDICES0; float4 weights:BLENDWEIGHT0; };
struct VSOutput { float4 position:SV_POSITION; float3 worldPosition:POSITION0; float3 color:COLOR; float3 normal:NORMAL; float4 tangent:TANGENT; float2 uv:TEXCOORD0; };
VSOutput VSMain(VSInput input) {
 VSOutput output; float4 localPosition=float4(input.position,1.0f); float3 localNormal=input.normal; float3 localTangent=input.tangent.xyz;
 if(SkinningEnabled!=0){float totalWeight=dot(input.weights,float4(1,1,1,1));if(totalWeight>1.0e-6f){float4 sp=0.0f;float3 sn=0.0f,st=0.0f;[unroll] for(uint i=0;i<4;++i){float w=input.weights[i];uint joint=input.joints[i];if(w<=0.0f||joint>=64)continue;matrix m=BonePalette[joint];sp+=mul(localPosition,m)*w;sn+=mul(localNormal,(float3x3)m)*w;st+=mul(localTangent,(float3x3)m)*w;}localPosition=sp/totalWeight;localNormal=normalize(sn/totalWeight);localTangent=st/totalWeight;}}
 const float4 worldPosition=mul(localPosition,World);output.position=mul(localPosition,WorldViewProjection);output.worldPosition=worldPosition.xyz;output.color=input.color;
 output.normal=normalize(mul(localNormal,(float3x3)NormalMatrix));float3 wt=mul(localTangent,(float3x3)World);wt-=output.normal*dot(wt,output.normal);output.tangent.xyz=normalize(wt);output.tangent.w=input.tangent.w*(determinant((float3x3)World)<0.0f?-1.0f:1.0f);output.uv=input.uv;return output;
}
