# Performance
The current implementation uses a type_index lookup, copies a shared-pointer subscriber snapshot per publication, stable-sorts that snapshot by listener priority, and invokes callbacks without holding the registry lock. Async work uses a bounded mutex/condition-variable queue and a configurable worker count.

No throughput or latency target is claimed. Benchmarks must report compiler, build mode, CPU, worker count, queue capacity, event size, subscriber count, warm-up, repetitions and percentile latency. Avoid publishing performance claims based on a single local run.
