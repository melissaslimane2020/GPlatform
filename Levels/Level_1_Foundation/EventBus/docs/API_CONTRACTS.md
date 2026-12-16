# API contracts
- Subscribe<T> callbacks must accept const T&. The returned EventSubscription is move-only and cancels on destruction.
- Publish<T> dispatches synchronously and returns EventResult. Listener exceptions are contained and represented as ListenerFailed; remaining listeners still run.
- PublishAsync<T> copies/moves an owned event value into the bounded queue and returns immediately with queue acceptance or QueueFull/Stopped.
- SubscribeFiltered<T> evaluates its predicate immediately before invoking the listener.
- EventSchema<T> may be specialized; Register<T> installs the validator for the bus. A false result rejects publication before any listener is invoked.
- Middleware is composed in registration order and must call next at most once. A middleware may return an explicit rejection result.
- EventPriority orders listeners of the same event type; it does not currently schedule queue jobs by priority.
