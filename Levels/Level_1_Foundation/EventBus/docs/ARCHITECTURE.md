# Architecture
The library is an in-process typed event service. Producers publish immutable-by-convention values; subscribers receive const references during callback execution. The bus owns the asynchronous queue and worker threads. Domain event structures remain owned by their domain modules (Scene, Resources, Runtime), not by this transport library.

Dispatch path: publish -> optional schema validation -> middleware chain -> stable priority-ordered subscriber snapshot -> callbacks -> atomic metrics. Subscriber registry locks are not held while user callbacks execute. Each subscription has a cancellation gate so Reset waits for an in-flight callback and prevents a later invocation. A one-shot subscription is deactivated before its callback begins.

Asynchronous publication stores an owned event value in a bounded queue. Queue closure either drains pending tasks or discards them according to Shutdown(drain). This is an in-process mechanism, not a durable message broker.
