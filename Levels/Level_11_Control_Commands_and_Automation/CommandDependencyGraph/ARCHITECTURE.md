# Architecture

## Graph model

An edge points from a prerequisite command to the command that depends on it. Each node stores the original command index, outgoing dependent nodes, and its incoming-edge count.

## Planning

`BuildExecutionOrder` copies indegrees and uses a min-priority queue for deterministic Kahn topological sorting. If not all nodes can be emitted, the graph contains a cycle; the method clears the partial plan and returns an error.

## Command-derived dependencies

`FromCommands` creates one node per scene command and adds ordering constraints for entity creation, repeated renames, transform resets, and repeated writes to position, rotation, and scale.

## Explicit non-goal in the current implementation

General semantic conflict detection (for example, incompatible writes to the same resource) is not implemented by the existing class. The module documentation records this boundary so the migration does not overstate functionality.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 11 may depend on systems in Level 11 and all lower levels (Levels 1 through 10). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
