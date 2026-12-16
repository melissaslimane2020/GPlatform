# Integration guide
Add the Events subdirectory before targets that link it, then link GPlatform::Events. Include Levels/Level_1_Foundation/EventBus/Events.hpp for the public umbrella or the narrow header required. The target is C++20 and exports its include directory.

World and ResourceManager should publish domain-owned event structs through an injected Events::EventBus reference. Do not let those systems own a second global bus. Runtime should create one bus, inject it into systems, stop producers before shutting down the bus, and drain or discard queued events according to an explicit shutdown policy. Existing Core/Engine consumers still require migration and compatibility review.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
