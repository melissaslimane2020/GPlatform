# Threading and lifetime
The subscription registry, queue, metrics and schema registry synchronize their shared state. Listener callbacks are not invoked while the registry mutex is held. A per-subscription recursive gate serializes invocations for that subscription and makes Reset wait for an active callback; recursive locking permits self-cancellation from within the callback.

With multiple workers, different subscriptions and different events may execute concurrently. A listener must synchronize its own mutable state. Async publication owns its event value, but any pointers or references stored inside that value remain the publisher's lifetime responsibility.

Call Shutdown from any thread; if called from a worker callback, that worker detaches itself and exits after the callback returns. Avoid blocking queue overflow from inside a listener when all workers could be occupied by producers.
