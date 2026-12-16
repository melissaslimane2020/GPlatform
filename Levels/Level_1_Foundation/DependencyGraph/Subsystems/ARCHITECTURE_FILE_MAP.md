# File map
- include/GPlatform/Subsystems/Subsystems.hpp: complete public contracts.
- Focused headers: stable include entry points for each API concept.
- src/Subsystems.cpp: registry, graph, validation, resolver, lifecycle, rollback, recovery, diagnostics, metrics, query, factory and handle implementations.
- tests/SubsystemsTests.cpp: executable behavior tests.
- integrations/: domain-specific registration bridges.
- cmake/: relocatable CMake package.
