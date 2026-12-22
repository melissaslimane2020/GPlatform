#include "GPlatform/Renderer/SkinningPass.hpp"
#include <DirectXMath.h>
#include <cmath>
#include <cstring>
namespace GPlatform::Renderer {
namespace {
bool Finite(const std::array<float,16>& m) noexcept { for(float v:m) if(!std::isfinite(v)) return false; return true; }
DirectX::XMMATRIX Load(const std::array<float,16>& a) noexcept { DirectX::XMFLOAT4X4 s{}; std::memcpy(&s,a.data(),sizeof(s)); return DirectX::XMLoadFloat4x4(&s); }
void Store3(DirectX::FXMVECTOR v,std::array<float,3>& a) noexcept { DirectX::XMFLOAT3 s{}; DirectX::XMStoreFloat3(&s,v); a={s.x,s.y,s.z}; }
}
bool SkinningPass::ValidateInfluences(std::size_t count,const std::vector<SkinningInfluence>& influences,std::size_t joints) noexcept {
 if(count==0||influences.size()!=count||joints==0||joints>MaxCpuBoneCount) return false;
 for(const auto& inf:influences){ double sum=0.0; for(std::size_t i=0;i<4;++i){const float w=inf.weights[i]; if(!std::isfinite(w)||w<0.0f||(w>0.0f&&inf.joints[i]>=joints)) return false; sum+=w;} if(sum>0.0&&std::abs(sum-1.0)>1.0e-3) return false; }
 return true;
}
bool SkinningPass::BuildBonePalette(const std::vector<std::array<float,16>>& inverseBind,const std::vector<std::array<float,16>>& pose,std::vector<std::array<float,16>>& output) noexcept {
 if(inverseBind.empty()||inverseBind.size()!=pose.size()||inverseBind.size()>MaxCpuBoneCount) return false;
 try { std::vector<std::array<float,16>> replacement; replacement.reserve(inverseBind.size()); for(std::size_t i=0;i<inverseBind.size();++i){if(!Finite(inverseBind[i])||!Finite(pose[i]))return false; const auto matrix=DirectX::XMMatrixMultiply(Load(inverseBind[i]),Load(pose[i])); DirectX::XMFLOAT4X4 s{}; DirectX::XMStoreFloat4x4(&s,matrix); std::array<float,16> values{}; std::memcpy(values.data(),&s,sizeof(s)); if(!Finite(values))return false; replacement.push_back(values);} output.swap(replacement); return true; } catch(...) { return false; }
}
bool SkinningPass::SkinCpu(const std::vector<SkinningVertex>& source,const std::vector<SkinningInfluence>& influences,const std::vector<std::array<float,16>>& palette,std::vector<SkinningVertex>& output) noexcept {
 if(!ValidateInfluences(source.size(),influences,palette.size()))return false;
 try { std::vector<SkinningVertex> result; result.reserve(source.size()); for(std::size_t i=0;i<source.size();++i){const auto& v=source[i]; const auto& inf=influences[i]; float total=0.0f; auto p=DirectX::XMVectorZero(),n=DirectX::XMVectorZero(),t=DirectX::XMVectorZero(); const auto vp=DirectX::XMVectorSet(v.position[0],v.position[1],v.position[2],1.0f); const auto vn=DirectX::XMVectorSet(v.normal[0],v.normal[1],v.normal[2],0.0f); const auto vt=DirectX::XMVectorSet(v.tangent[0],v.tangent[1],v.tangent[2],0.0f); for(std::size_t j=0;j<4;++j){const float w=inf.weights[j];if(w<=0.0f)continue;const auto m=Load(palette[inf.joints[j]]);p=DirectX::XMVectorAdd(p,DirectX::XMVectorScale(DirectX::XMVector3TransformCoord(vp,m),w));n=DirectX::XMVectorAdd(n,DirectX::XMVectorScale(DirectX::XMVector3TransformNormal(vn,m),w));t=DirectX::XMVectorAdd(t,DirectX::XMVectorScale(DirectX::XMVector3TransformNormal(vt,m),w));total+=w;} if(total<=1.0e-8f){result.push_back(v);continue;} p=DirectX::XMVectorScale(p,1.0f/total);n=DirectX::XMVector3Normalize(DirectX::XMVectorScale(n,1.0f/total));t=DirectX::XMVectorScale(t,1.0f/total);t=DirectX::XMVectorSubtract(t,DirectX::XMVectorScale(n,DirectX::XMVectorGetX(DirectX::XMVector3Dot(n,t))));if(DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(t))<=1.0e-12f){const auto axis=std::abs(DirectX::XMVectorGetY(n))<0.9f?DirectX::XMVectorSet(0,1,0,0):DirectX::XMVectorSet(1,0,0,0);t=DirectX::XMVector3Cross(axis,n);}t=DirectX::XMVector3Normalize(t);SkinningVertex out=v;Store3(p,out.position);Store3(n,out.normal);std::array<float,3> tangent{};Store3(t,tangent);out.tangent[0]=tangent[0];out.tangent[1]=tangent[1];out.tangent[2]=tangent[2];result.push_back(out);} output.swap(result);return true;}catch(...){return false;}
}
}
