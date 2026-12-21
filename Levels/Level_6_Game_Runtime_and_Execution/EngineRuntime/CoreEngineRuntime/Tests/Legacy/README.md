# Legacy runtime test archive

The archived root-Core tests exercised removed `GPlatform::Core` APIs that no longer belong to the Engine Runtime public interface. Their source is retained for audit/history, but they are deliberately not compiled against invented compatibility headers.

Replacement coverage is owned by current Level 6 and subsystem tests:

| Archived test | Active regression coverage |
|---|---|
| `Archive/LegacyCoreSystemsIntegrationTests.cpp` | Level 1 EventBus/MemoryResources/JobSystem tests; Level 2 AssetCooking tests; Level 3 ECSWorld/SceneManager/WorldPersistence tests; Level 4 Geometry tests |
| `Archive/LegacyRuntimeFaultRecoveryTests.cpp` | `../Runtime/FaultIsolationTests.cpp`, `../Runtime/LifecycleOrchestrationTests.cpp`, RuntimeDiagnostics failure-recovery tests |
| `Archive/LegacyRuntimeStateMachineTests.cpp` | `../Runtime/LifecycleOrchestrationTests.cpp`, `../Runtime/DeterministicRuntimeTests.cpp` |
| `Archive/LegacyCrossSubsystemStressTests.cpp` | Level 1 JobSystem/EventBus/MemoryResources stress and concurrency tests; Level 3 WorldRuntimeManagement/ECSWorld stress tests |

Keep unit, integration, stress, and benchmark targets distinct. A cross-subsystem test belongs in an explicitly named integration/stress suite, never in a generic Core unit-test bucket.
