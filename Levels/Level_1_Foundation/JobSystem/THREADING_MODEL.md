# Threading model

Only JobSystem worker threads execute submitted jobs. Submit is thread-safe and rejects work after shutdown begins. Queue capacity applies to pending queued jobs; blocked producers are released as workers dequeue. Priorities are ordered Critical, High, Normal, Low, Background. Affinity is a 32-bit worker mask and invalid masks are rejected.

Shutdown never attempts unsafe thread termination. Its timeout is diagnostic: workers are still joined to preserve object lifetime. JobGroup cancellation is cooperative and is observed through std::stop_token; a task that ignores its token cannot be forcibly stopped. RuntimeTaskCoordinator waits for every task in a ready batch before advancing the graph; on failure it joins the batch and propagates the first exception.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 1 is the foundation and has no lower-level dependency. No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
