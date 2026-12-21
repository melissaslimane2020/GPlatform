# Level 3 — 3D World and Scenes

## Purpose and ownership

Level 3 is the sole owner of the World and Scene domain: world/entity/component data, scene identity/composition, scene transitions, persistence, synchronization, streaming and system scheduling over a World. Runtime and editor consumers may own particular World/Scene instances, but may not define competing World or Scene models or lifecycle semantics.

## Systems present in this level

| System directory | Actual responsibility | Boundary |
|---|---|---|
| `ECSWorld/` | World, entity/component identity, storage, queries and structural mutation | Canonical live World data model |
| `SceneManager/` | Scene orchestration, scene operations and multi-scene coordination | Does not replace ECSWorld or persistence |
| `WorldPersistence/` | World/Scene serialization, schema migration and persistence | Owns serialization, not live World identity |
| `AsyncSceneLoading/` | Asynchronous scene loading orchestration | Does not own scene model |
| `DifferentialSceneSnapshots/` | Differential world/scene snapshots | Does not own canonical scene state |
| `EntityRelationshipManager/` | Entity relationship operations beyond core ECS storage | Consumes ECSWorld |
| `SceneInstancing/` | Scene instance composition and lifecycle | Consumes canonical Scene/World |
| `SceneRecovery/` | Scene operation recovery | Does not own project recovery |
| `SceneReferenceManagement/` | Scene-to-scene references | Does not own asset references |
| `SceneRuntimeSynchronization/` | Synchronize runtime world changes with consumers | Does not own runtime session |
| `SceneWorldTransition/` | World/scene transition workflows | Does not define another Scene model |
| `SystemScheduler/` | Schedule and execute systems against a World | Does not own the game frame loop or worker pool |
| `TransactionalSceneSave/` | Transactional scene-save workflow | Does not replace WorldPersistence or project transactions |
| `TransformSystem/` | Transform hierarchy and derived transforms | Consumes ECSWorld relationships |
| `WorldRuntimeManagement/` | Runtime-oriented world coordination within Level 3 | Does not own game/session lifecycle |
| `WorldStateSynchronization/` | World state synchronization | Does not own World data model |
| `WorldStreaming/` | Streaming world regions/content | Does not own asset identity |

## Contract and dependencies

- Level 3 consumes Level 1 foundational services and Level 2 canonical asset references.
- Level 3 owns all World/Scene domain types and lifecycle rules.
- Level 2 `AssetReference` may be stored in scene components; Level 3 must not redeclare it.
- Level 6 `GameSessionController` may create and own a disposable runtime Scene instance, but the Scene and World types remain Level 3 contracts.
- Level 6 `FrameExecutionPipeline` invokes Level 3 `SystemScheduler`; the scheduler does not own or duplicate the frame pipeline.

Only the 17 system directories listed above are declared as Level 3 systems in this snapshot.
