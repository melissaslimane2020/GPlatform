# Resource Model

A resource has an identity, type, descriptor, state, owner/lifetime, dependencies, and disposal strategy. Handles must make validity and ownership explicit.

Loading should support asynchronous execution and cancellation where useful. The manager must define duplicate-load coalescing, dependency ordering, cache policy, invalidation, reload behavior, failure propagation, and safe disposal.

GPU resources must additionally respect graphics-context/device lifetime and thread affinity. Core should provide generic lifecycle contracts; renderer-specific GPU allocation remains in Rendering.
