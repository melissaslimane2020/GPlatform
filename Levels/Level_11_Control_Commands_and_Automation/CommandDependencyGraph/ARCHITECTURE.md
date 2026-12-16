# Architecture

## Graph model

An edge points from a prerequisite command to the command that depends on it. Each node stores the original command index, outgoing dependent nodes, and its incoming-edge count.

## Planning

`BuildExecutionOrder` copies indegrees and uses a min-priority queue for deterministic Kahn topological sorting. If not all nodes can be emitted, the graph contains a cycle; the method clears the partial plan and returns an error.

## Command-derived dependencies

`FromCommands` creates one node per scene command and adds ordering constraints for entity creation, repeated renames, transform resets, and repeated writes to position, rotation, and scale.

## Explicit non-goal in the current implementation

General semantic conflict detection (for example, incompatible writes to the same resource) is not implemented by the existing class. The module documentation records this boundary so the migration does not overstate functionality.
