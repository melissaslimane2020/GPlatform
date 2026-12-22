# Resource Streaming and GPU Residency

`ResourceStreaming` is the Level 5 owner of backend-neutral GPU residency policy. It does not own graphics API handles or queue submission primitives. A renderer backend implements `IResidencyBackend` and remains responsible for scheduling uploads on its legal API thread, signaling upload completion only after the resource is usable, and deferring destruction until the supplied last-use fence has completed.

## Policy

- Budgets are independent for textures, meshes, geometry buffers, render targets, shaders, and other resources. The default budget is unlimited until the renderer supplies device-derived limits.
- Admission reserves the declared GPU byte count before upload submission. A resource larger than its class budget fails explicitly.
- Eviction chooses the lowest-priority eligible resource first, then the least-recently-used resource within that priority. Pinned resources, resources with active `ResidencyLease`s, and resources whose last-use fence exceeds the completed fence are ineligible.
- Upload and eviction are asynchronous backend operations. Their completion callbacks are the only points at which residency accounting is committed or released.
- Reload is generation-based. The old allocation is retired only after leases and fences permit it; the replacement receives a newer generation. Late or duplicate callbacks cannot publish over a newer generation.
- Lowering a budget triggers background eviction. If all candidates are pinned, leased, in flight, or higher priority than the incoming request, admission remains queued rather than violating safety or the budget.

## Integration contract

The renderer registers each reloadable GPU resource with a stable nonzero ID, resource class, expected GPU allocation size, priority, pin policy, and CPU-side loader. Runtime streaming calls `RequestResident`; draw submission acquires a `ResidencyLease` for the duration of CPU-side use and calls `MarkUsed` with the submission fence. The renderer reports monotonically increasing completed fences through `UpdateCompletedFence`. Device-specific backends implement `UploadAsync` and `EvictAsync`; they must invoke each accepted completion exactly once. The backend object must outlive the manager and its `Shutdown()` call. Shutdown stops admission, drains outstanding backend operations, waits for all active leases to be released, and then retires every resident allocation using its last-use fence. Callers must release their leases before calling Shutdown.

The manager intentionally contains no D3D11, D3D12, or Vulkan headers. This keeps policy shared across backends while preserving API-specific synchronization and resource destruction inside each backend.
