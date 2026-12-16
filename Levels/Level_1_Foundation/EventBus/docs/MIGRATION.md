# Migration
1. Inventory every include, class, CMake source and test referencing Core::EventBus, Engine::EventBus, AdvancedEventBus, AsyncEventQueue or DistributedEventNode.
2. Migrate call sites to GPlatform::Events::EventBus and preserve domain event types in their owning modules.
3. Replace JobSystem coupling with the Events-owned queue or a future injected executor abstraction.
4. Convert old observer failure callbacks, schema hooks and middleware into the new contracts.
5. Update CMake targets and package exports; ensure no old event implementation source is compiled in parallel.
6. Run unit, integration, concurrency, stress and failure tests before removing compatibility adapters or legacy files.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
