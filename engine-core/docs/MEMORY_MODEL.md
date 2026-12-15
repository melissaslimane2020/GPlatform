# Memory Model

Track ownership and lifetime for native buffers, direct buffers, pooled objects, CPU-side assets, and platform resources where applicable.

Define allocation categories, budgets, high-water marks, pressure notifications, and deterministic release paths. Pooling is justified only by measured allocation pressure and must specify capacity, growth, eviction, reset, and thread-safety policies.

Do not claim deterministic control over managed-runtime garbage collection. Distinguish managed heap, native memory, GPU memory, and OS-reported process memory in diagnostics.
