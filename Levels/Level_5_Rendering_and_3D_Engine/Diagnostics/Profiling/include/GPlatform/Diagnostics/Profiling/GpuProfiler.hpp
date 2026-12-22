#pragma once
#include "GPlatform/Renderer/RenderGraph.hpp"
#include <d3d11.h>
#include <wrl/client.h>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
namespace GPlatform::Diagnostics::Profiling {
struct CpuPassTiming { std::string name; double milliseconds = 0.0; };
struct GpuPassTiming { std::string name; double milliseconds = 0.0; };
struct CpuFrameMetrics { std::uint64_t frameIndex = 0; double frameMilliseconds = 0.0; std::vector<CpuPassTiming> passes; };
struct GpuFrameMetrics { std::uint64_t frameIndex = 0; double frameMilliseconds = 0.0; std::vector<GpuPassTiming> passes; std::uint32_t droppedPassTimings = 0; };
struct GpuProfilerSnapshot { std::vector<CpuFrameMetrics> cpuFrames; std::vector<GpuFrameMetrics> gpuFrames; std::uint64_t droppedGpuFrames = 0; std::uint64_t droppedGpuPassTimings = 0; };
class GpuProfiler final {
public:
 explicit GpuProfiler(std::size_t historyCapacity = 120) noexcept;
 ~GpuProfiler();
 GpuProfiler(const GpuProfiler&) = delete; GpuProfiler& operator=(const GpuProfiler&) = delete;
 [[nodiscard]] bool Initialize(ID3D11Device*, ID3D11DeviceContext*, std::uint32_t maximumPassesPerFrame = 128, std::uint32_t bufferedFrames = 4) noexcept;
 void Shutdown() noexcept;
 [[nodiscard]] bool BeginFrame(std::uint64_t frameIndex) noexcept;
 [[nodiscard]] bool BeginPass(std::string_view name) noexcept;
 void EndPass() noexcept; void EndFrame() noexcept;
 [[nodiscard]] bool Poll() noexcept;
 [[nodiscard]] GpuProfilerSnapshot Snapshot() const;
 [[nodiscard]] Renderer::RenderGraph::ExecutionCallbacks RenderGraphCallbacks();
 [[nodiscard]] bool IsInitialized() const noexcept { return m_initialized; }
private:
 struct PassQueries { Microsoft::WRL::ComPtr<ID3D11Query> begin, end; };
 struct FrameSlot { Microsoft::WRL::ComPtr<ID3D11Query> disjoint, frameBegin, frameEnd; std::vector<PassQueries> passQueries; std::vector<std::string> passNames; std::uint32_t passCount=0,droppedPassTimings=0; std::uint64_t frameIndex=0; bool pending=false; };
 [[nodiscard]] bool CheckRenderThread() const noexcept;
 [[nodiscard]] bool CreateQuery(ID3D11Device*,D3D11_QUERY,Microsoft::WRL::ComPtr<ID3D11Query>*) noexcept;
 void PublishCpuFrame(CpuFrameMetrics) noexcept; void PublishGpuFrame(GpuFrameMetrics) noexcept; void ReleaseSlot(FrameSlot&) noexcept;
 const std::size_t m_historyCapacity;
 Microsoft::WRL::ComPtr<ID3D11Device> m_device; Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
 std::vector<FrameSlot> m_slots; std::size_t m_nextSlot=0,m_activeSlot=static_cast<std::size_t>(-1);
 std::uint32_t m_maximumPasses=0; std::thread::id m_renderThread{};
 bool m_initialized=false,m_frameActive=false,m_passActive=false; std::uint64_t m_activeFrameIndex=0;
 std::chrono::steady_clock::time_point m_cpuFrameStart{},m_cpuPassStart{};
 std::string m_activePassName; std::size_t m_activeGpuPass=static_cast<std::size_t>(-1);
 std::vector<CpuPassTiming> m_cpuPasses; mutable std::mutex m_snapshotMutex; GpuProfilerSnapshot m_snapshot;
};
} // namespace GPlatform::Diagnostics::Profiling
