# Architecture

`GPlatformJobSystem` is the single compiled owner of the scheduler. Public API types are separated from implementation. JobSystem owns worker threads and per-worker priority deques; each queued entry carries an allowed-worker bit mask. A worker consumes its own queue first and may steal only jobs whose affinity mask includes it.

JobGroup is a scoped submission/cancellation layer over JobSystem, not a second thread pool. RuntimeTaskCoordinator builds a directed acyclic execution graph from explicit dependencies and resource hazards. Read/read access is compatible; any write conflict introduces a registration-order edge. Ready nodes execute as a batch and all futures in a batch are joined before dependent work is admitted.

Synchronization helpers are concrete primitives built from standard C++ synchronization facilities.