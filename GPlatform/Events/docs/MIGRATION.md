# Migration
1. Inventory every include, class, CMake source and test referencing Core::EventBus, Engine::EventBus, AdvancedEventBus, AsyncEventQueue or DistributedEventNode.
2. Migrate call sites to GPlatform::Events::EventBus and preserve domain event types in their owning modules.
3. Replace JobSystem coupling with the Events-owned queue or a future injected executor abstraction.
4. Convert old observer failure callbacks, schema hooks and middleware into the new contracts.
5. Update CMake targets and package exports; ensure no old event implementation source is compiled in parallel.
6. Run unit, integration, concurrency, stress and failure tests before removing compatibility adapters or legacy files.
