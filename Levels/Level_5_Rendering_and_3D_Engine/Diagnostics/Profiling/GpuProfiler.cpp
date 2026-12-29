#include "GPlatform/Diagnostics/Profiling/GpuProfiler.hpp"
#include <algorithm>
#include <cmath>
#include <utility>
namespace GPlatform::Diagnostics::Profiling {
namespace {
constexpr UINT QueryFlags=D3D11_ASYNC_GETDATA_DONOTFLUSH;
constexpr std::size_t InvalidSlot=static_cast<std::size_t>(-1);
double TimestampMilliseconds(std::uint64_t begin,std::uint64_t end,std::uint64_t frequency) noexcept {
 if(frequency==0||end<begin)return 0.0;
 const long double value=static_cast<long double>(end-begin)*1000.0L/static_cast<long double>(frequency);
 const double result=static_cast<double>(value); return std::isfinite(result)&&result>=0.0?result:0.0;
}
}
GpuProfiler::GpuProfiler(std::size_t historyCapacity) noexcept:m_historyCapacity((std::max)(std::size_t{1},historyCapacity)){}
GpuProfiler::~GpuProfiler(){Shutdown();}
bool GpuProfiler::CreateQuery(ID3D11Device* device,D3D11_QUERY type,Microsoft::WRL::ComPtr<ID3D11Query>* output) noexcept {
 if(!device||!output)return false; D3D11_QUERY_DESC desc{}; desc.Query=type; return SUCCEEDED(device->CreateQuery(&desc,output->GetAddressOf()));
}
bool GpuProfiler::Initialize(ID3D11Device* device,ID3D11DeviceContext* context,std::uint32_t maximumPassesPerFrame,std::uint32_t bufferedFrames) noexcept {
 if(m_initialized||!device||!context||maximumPassesPerFrame==0||maximumPassesPerFrame>1024||bufferedFrames<2||bufferedFrames>16)return false;
 try {
  std::vector<FrameSlot> slots(bufferedFrames);
  for(auto& slot:slots) {
   if(!CreateQuery(device,D3D11_QUERY_TIMESTAMP_DISJOINT,&slot.disjoint)||!CreateQuery(device,D3D11_QUERY_TIMESTAMP,&slot.frameBegin)||!CreateQuery(device,D3D11_QUERY_TIMESTAMP,&slot.frameEnd))return false;
   slot.passQueries.resize(maximumPassesPerFrame); slot.passNames.reserve(maximumPassesPerFrame);
   for(auto& pass:slot.passQueries)if(!CreateQuery(device,D3D11_QUERY_TIMESTAMP,&pass.begin)||!CreateQuery(device,D3D11_QUERY_TIMESTAMP,&pass.end))return false;
  }
  m_device=device;m_context=context;m_slots=std::move(slots);m_maximumPasses=maximumPassesPerFrame;m_renderThread=std::this_thread::get_id();m_nextSlot=0;m_activeSlot=InvalidSlot;{std::lock_guard lock(m_snapshotMutex);m_snapshot={};}m_initialized=true;return true;
 }catch(...){m_slots.clear();m_device.Reset();m_context.Reset();return false;}
}
bool GpuProfiler::CheckRenderThread()const noexcept{return m_initialized&&std::this_thread::get_id()==m_renderThread;}
void GpuProfiler::ReleaseSlot(FrameSlot& slot)noexcept{slot.pending=false;slot.passCount=0;slot.droppedPassTimings=0;slot.passNames.clear();}
void GpuProfiler::Shutdown()noexcept{if(m_frameActive&&CheckRenderThread()){if(m_passActive)EndPass();EndFrame();}m_slots.clear();m_device.Reset();m_context.Reset();m_initialized=false;m_frameActive=false;m_passActive=false;m_activeSlot=InvalidSlot;m_maximumPasses=0;m_renderThread={};}
void GpuProfiler::PublishCpuFrame(CpuFrameMetrics frame)noexcept{try{std::lock_guard lock(m_snapshotMutex);m_snapshot.cpuFrames.push_back(std::move(frame));if(m_snapshot.cpuFrames.size()>m_historyCapacity)m_snapshot.cpuFrames.erase(m_snapshot.cpuFrames.begin());}catch(...){}}
void GpuProfiler::PublishGpuFrame(GpuFrameMetrics frame)noexcept{try{std::lock_guard lock(m_snapshotMutex);m_snapshot.droppedGpuPassTimings+=frame.droppedPassTimings;m_snapshot.gpuFrames.push_back(std::move(frame));if(m_snapshot.gpuFrames.size()>m_historyCapacity)m_snapshot.gpuFrames.erase(m_snapshot.gpuFrames.begin());}catch(...){}}
bool GpuProfiler::Poll()noexcept{
 if(!CheckRenderThread())return false;bool healthy=true;
 for(auto& slot:m_slots){
  if(!slot.pending)continue;D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
  HRESULT result=m_context->GetData(slot.disjoint.Get(),&disjoint,sizeof(disjoint),QueryFlags);if(result==S_FALSE)continue;
  if(FAILED(result)){std::lock_guard lock(m_snapshotMutex);++m_snapshot.droppedGpuFrames;ReleaseSlot(slot);healthy=false;continue;}
  std::uint64_t frameBegin=0,frameEnd=0;
  result=m_context->GetData(slot.frameBegin.Get(),&frameBegin,sizeof(frameBegin),QueryFlags);if(result==S_FALSE)continue;
  if(FAILED(result)){std::lock_guard lock(m_snapshotMutex);++m_snapshot.droppedGpuFrames;ReleaseSlot(slot);healthy=false;continue;}
  result=m_context->GetData(slot.frameEnd.Get(),&frameEnd,sizeof(frameEnd),QueryFlags);if(result==S_FALSE)continue;
  if(FAILED(result)){std::lock_guard lock(m_snapshotMutex);++m_snapshot.droppedGpuFrames;ReleaseSlot(slot);healthy=false;continue;}
  std::vector<GpuPassTiming> timings;try{timings.reserve(slot.passCount);}catch(...){std::lock_guard lock(m_snapshotMutex);++m_snapshot.droppedGpuFrames;ReleaseSlot(slot);healthy=false;continue;}
  bool pending=false,failed=false;
  for(std::uint32_t i=0;i<slot.passCount;++i){std::uint64_t begin=0,end=0;
   result=m_context->GetData(slot.passQueries[i].begin.Get(),&begin,sizeof(begin),QueryFlags);if(result==S_FALSE){pending=true;break;}if(FAILED(result)){failed=true;break;}
   result=m_context->GetData(slot.passQueries[i].end.Get(),&end,sizeof(end),QueryFlags);if(result==S_FALSE){pending=true;break;}if(FAILED(result)){failed=true;break;}
   timings.push_back({slot.passNames[i],TimestampMilliseconds(begin,end,disjoint.Frequency)});
  }
  if(pending)continue;
  if(failed||disjoint.Disjoint||disjoint.Frequency==0||frameEnd<frameBegin){std::lock_guard lock(m_snapshotMutex);++m_snapshot.droppedGpuFrames;ReleaseSlot(slot);healthy=healthy&&!failed;continue;}
  PublishGpuFrame({slot.frameIndex,TimestampMilliseconds(frameBegin,frameEnd,disjoint.Frequency),std::move(timings),slot.droppedPassTimings});ReleaseSlot(slot);
 }return healthy;
}
bool GpuProfiler::BeginFrame(std::uint64_t frameIndex)noexcept{
 if(!CheckRenderThread()||m_frameActive)return false;(void)Poll();m_activeFrameIndex=frameIndex;m_cpuFrameStart=std::chrono::steady_clock::now();m_cpuPasses.clear();m_activeSlot=InvalidSlot;
 for(std::size_t offset=0;offset<m_slots.size();++offset){const std::size_t index=(m_nextSlot+offset)%m_slots.size();auto& slot=m_slots[index];if(slot.pending)continue;
  slot.frameIndex=frameIndex;slot.passCount=0;slot.droppedPassTimings=0;slot.passNames.clear();m_context->Begin(slot.disjoint.Get());m_context->End(slot.frameBegin.Get());m_activeSlot=index;m_nextSlot=(index+1)%m_slots.size();break;}
 m_frameActive=true;return true;
}
bool GpuProfiler::BeginPass(std::string_view name)noexcept{
 if(!CheckRenderThread()||!m_frameActive||m_passActive||name.empty()||name.size()>256)return false;try{m_activePassName.assign(name);}catch(...){return false;}
 m_cpuPassStart=std::chrono::steady_clock::now();m_activeGpuPass=InvalidSlot;
 if(m_activeSlot!=InvalidSlot){auto& slot=m_slots[m_activeSlot];if(slot.passCount<m_maximumPasses){
  try{slot.passNames.push_back(m_activePassName);m_activeGpuPass=slot.passCount;m_context->End(slot.passQueries[m_activeGpuPass].begin.Get());}
  catch(...){++slot.droppedPassTimings;}
 }else ++slot.droppedPassTimings;}
 m_passActive=true;return true;
}
void GpuProfiler::EndPass()noexcept{
 if(!CheckRenderThread()||!m_frameActive||!m_passActive)return;const auto end=std::chrono::steady_clock::now();
 try{m_cpuPasses.push_back({m_activePassName,std::chrono::duration<double,std::milli>(end-m_cpuPassStart).count()});}catch(...){}
 if(m_activeSlot!=InvalidSlot&&m_activeGpuPass!=InvalidSlot){auto& slot=m_slots[m_activeSlot];m_context->End(slot.passQueries[m_activeGpuPass].end.Get());++slot.passCount;}
 m_activeGpuPass=InvalidSlot;m_activePassName.clear();m_passActive=false;
}
void GpuProfiler::EndFrame()noexcept{
 if(!CheckRenderThread()||!m_frameActive)return;if(m_passActive)EndPass();
 if(m_activeSlot!=InvalidSlot){auto& slot=m_slots[m_activeSlot];m_context->End(slot.frameEnd.Get());m_context->End(slot.disjoint.Get());slot.pending=true;}
 else{std::lock_guard lock(m_snapshotMutex);++m_snapshot.droppedGpuFrames;}
 const auto end=std::chrono::steady_clock::now();CpuFrameMetrics frame{};frame.frameIndex=m_activeFrameIndex;
 frame.frameMilliseconds=std::chrono::duration<double,std::milli>(end-m_cpuFrameStart).count();frame.passes=std::move(m_cpuPasses);PublishCpuFrame(std::move(frame));
 m_activeSlot=InvalidSlot;m_frameActive=false;m_passActive=false;
}
GpuProfilerSnapshot GpuProfiler::Snapshot()const{std::lock_guard lock(m_snapshotMutex);return m_snapshot;}
Renderer::RenderGraph::ExecutionCallbacks GpuProfiler::RenderGraphCallbacks(){
 Renderer::RenderGraph::ExecutionCallbacks callbacks;
 callbacks.onPassBegin=[this](std::string_view name,Renderer::RenderPassHandle){(void)BeginPass(name);};
 callbacks.onPassEnd=[this](std::string_view,Renderer::RenderPassHandle){EndPass();};return callbacks;
}
} // namespace GPlatform::Diagnostics::Profiling
