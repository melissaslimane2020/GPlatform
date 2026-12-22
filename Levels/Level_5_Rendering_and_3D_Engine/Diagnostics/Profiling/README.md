# GPU profiling

GPlatformGpuProfiler is the Level 5 owner of render-frame and render-pass timing. Its native query implementation currently targets the Direct3D 11 renderer.

## Timing contract
- CPU frame and CPU pass durations use std::chrono::steady_clock.
- GPU frame and GPU pass durations use D3D11 timestamp queries bracketed by D3D11_QUERY_TIMESTAMP_DISJOINT.
- CPU and GPU samples are published in separate collections and retain the same caller-supplied frame index. They are never added or presented as one duration.
- A GPU duration is valid only when the disjoint query reports a stable, non-zero timestamp frequency and the end timestamp is not earlier than its start.
- Poll uses D3D11_ASYNC_GETDATA_DONOTFLUSH. It does not flush, spin, or wait for the GPU.
- A bounded query-slot ring prevents query reuse while the GPU may still write results. If every slot is in flight, CPU measurements continue and the GPU frame is counted as dropped.
- Pass query capacity is fixed at initialization. Additional passes remain CPU-profiled and are counted as dropped GPU pass timings.
- Call Shutdown before releasing the associated device/context during device loss or renderer shutdown, then initialize against the new device generation.

## RenderGraph integration
Call BeginFrame(frameIndex) before executing the compiled graph, pass RenderGraphCallbacks() to RenderGraph::Execute, then call EndFrame(). The callbacks timestamp the actual pass callback body. Graph compilation and barrier setup are outside pass timings. Call Poll periodically on the render thread; diagnostics threads may safely consume Snapshot().

## Build and tests
The profiler is built by the Level 5 CMake graph and links to the existing D3D11 render-core target. GPlatformGpuProfilerTests creates a WARP device, executes two real render-graph passes, and verifies CPU pass samples and asynchronous GPU timestamp samples.

GPU timings are driver observations, not deterministic test constants. Tests validate availability, identity, non-negative values, and separation from CPU timings rather than asserting a fixed duration.
