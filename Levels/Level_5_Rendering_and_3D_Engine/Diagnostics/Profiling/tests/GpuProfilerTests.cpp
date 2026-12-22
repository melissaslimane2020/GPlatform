#include "GPlatform/Diagnostics/Profiling/GpuProfiler.hpp"
#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <cassert>
#include <chrono>
#include <iterator>
#include <thread>
using Microsoft::WRL::ComPtr;
using namespace GPlatform::Diagnostics::Profiling;
using namespace GPlatform::Renderer;
namespace {
void TestTimestampQueriesAndSeparateCpuGpuMetrics(){
 ComPtr<ID3D11Device> device;ComPtr<ID3D11DeviceContext> context;D3D_FEATURE_LEVEL selected{};
 constexpr D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_10_1,D3D_FEATURE_LEVEL_10_0};
 assert(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,levels,static_cast<UINT>(std::size(levels)),D3D11_SDK_VERSION,&device,&selected,&context)));
 D3D11_TEXTURE2D_DESC desc{};desc.Width=32;desc.Height=32;desc.MipLevels=1;desc.ArraySize=1;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
 ComPtr<ID3D11Texture2D> texture;ComPtr<ID3D11RenderTargetView> target;
 assert(SUCCEEDED(device->CreateTexture2D(&desc,nullptr,&texture)));assert(SUCCEEDED(device->CreateRenderTargetView(texture.Get(),nullptr,&target)));
 GpuProfiler profiler(16);assert(profiler.Initialize(device.Get(),context.Get(),16,3));RenderGraph graph;
 const auto resource=graph.CreateResource({"BackBuffer",true,RenderResourceState::RenderTarget});
 const auto geometry=graph.AddPass("Geometry",[&]{constexpr float clear[]{0.1f,0.2f,0.3f,1.0f};context->ClearRenderTargetView(target.Get(),clear);std::this_thread::sleep_for(std::chrono::milliseconds(2));});
 const auto post=graph.AddPass("PostProcess",[&]{constexpr float clear[]{0.3f,0.2f,0.1f,1.0f};context->ClearRenderTargetView(target.Get(),clear);});
 assert(resource&&geometry&&post);assert(graph.Write(geometry,resource,RenderResourceState::RenderTarget));assert(graph.DependsOn(post,geometry));
 CompiledRenderGraph compiled;assert(graph.Compile(&compiled));assert(profiler.BeginFrame(42));const auto callbacks=profiler.RenderGraphCallbacks();
 assert(graph.Execute(compiled,{},callbacks));profiler.EndFrame();context->Flush();
 for(int attempt=0;attempt<500;++attempt){(void)profiler.Poll();if(!profiler.Snapshot().gpuFrames.empty())break;Sleep(1);}
 const auto snapshot=profiler.Snapshot();assert(snapshot.cpuFrames.size()==1&&snapshot.cpuFrames[0].frameIndex==42);
 assert(snapshot.cpuFrames[0].frameMilliseconds>=0.0&&snapshot.cpuFrames[0].passes.size()==2);
 assert(snapshot.cpuFrames[0].passes[0].name=="Geometry"&&snapshot.cpuFrames[0].passes[1].name=="PostProcess");
 assert(snapshot.gpuFrames.size()==1&&snapshot.gpuFrames[0].frameIndex==42);
 assert(snapshot.gpuFrames[0].frameMilliseconds>=0.0&&snapshot.gpuFrames[0].passes.size()==2);
 assert(snapshot.gpuFrames[0].passes[0].name=="Geometry"&&snapshot.gpuFrames[0].passes[1].name=="PostProcess");
 assert(snapshot.gpuFrames[0].passes[0].milliseconds>=0.0&&snapshot.gpuFrames[0].passes[1].milliseconds>=0.0);profiler.Shutdown();
}
void TestInvalidLifecycle(){GpuProfiler profiler;assert(!profiler.BeginFrame(1));assert(!profiler.BeginPass("outside-frame"));assert(!profiler.Initialize(nullptr,nullptr));profiler.Shutdown();}
}
int main(){TestTimestampQueriesAndSeparateCpuGpuMetrics();TestInvalidLifecycle();return 0;}
