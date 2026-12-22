# RenderGraph

Level 5 owns the backend-neutral render dependency graph. It models logical resources,
render passes, access declarations, pass dependencies, deterministic execution order,
and resource barriers. Graphics backends remain responsible for translating the
compiled barrier records into API-specific commands.

## Public interface

Include `GPlatform/Renderer/RenderGraph.hpp` and link
`GPlatform::RenderGraph`.

- `CreateResource` registers a uniquely named logical resource. Transient resources
  start uninitialized. Imported resources must declare a non-Undefined initial state.
- `AddPass` registers a uniquely named pass and an optional execution callback.
- `Read` and `Write` declare one access to a resource per pass. Undefined states,
  invalid handles, and duplicate accesses are rejected.
- `DependsOn(pass, prerequisite)` adds an explicit ordering edge.
- `Compile` validates resource initialization, derives RAW/WAR/WAW hazards, performs
  stable topological sorting, rejects cycles, and emits barriers before each pass.
- `Execute` invokes the optional backend barrier callback for every `barriersBefore`
  record, then invokes the pass callback. Returning `false` from the barrier callback
  aborts execution before that pass.

## Dependency and barrier semantics

Explicit dependencies are topologically resolved first. Resource hazards are then
inferred in that order, with pass-registration order used as the stable tie-breaker
for otherwise independent passes. This permits a consumer to be registered before its
producer when an explicit dependency declares that ordering. The graph derives
read-after-write, write-after-read, and write-after-write edges; any resulting cycle
is reported by `Compile`. A transient read with no earlier producer in the resolved
order is rejected.

A read of a transient resource before its first write is invalid. Imported resources
are considered initialized in their declared initial state. A transient resource's
first use emits an Undefined-to-use transition; subsequent state changes emit transition
barriers. A write followed by another unordered-access access in the same state emits a
UAV barrier, including write-to-read hazards. The graph does not silently infer a read/write alias within one pass; split
such work into explicit passes so the dependency and synchronization boundary is clear.

The compiled graph contains logical barriers, not native D3D12/Vulkan barrier objects.
Backend-specific queue ownership, subresource ranges, pipeline stages, access masks,
and synchronization scopes must be supplied by the backend integration when those
details become available from resource descriptors.

## Tests

With `GPLATFORM_BUILD_TESTS=ON`, CMake builds `GPlatformRenderGraphTests` and
registers `GPlatform.RenderGraph` with CTest. Coverage includes duplicate names,
transient read-before-write rejection, imported initial states, explicit dependencies,
RAW/WAR ordering, state transitions, callback order, invalid handles, and cycle
detection.
