# Lifecycle
EngineRuntime states: Created -> Initializing -> Initialized -> Running -> Stopping -> Stopped. Initialization failure transitions to Failed after rolling back successfully initialized subsystems and stopping the worker pool. Subsystem registration is accepted only in Created. Shutdown is idempotent for Created and Stopped.
