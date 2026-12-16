# Runtime Plugin Architecture

GPlatform runtime plugins are native Windows DLLs loaded into the running process. The runtime exposes a versioned host contract and owns registration, callback lifetime, dependency checks, and module release.

## ABI contract

A plugin exports one symbol:

\`GPlatformGetRuntimePluginV1\`

It returns a static \`RuntimePluginDescriptorV1\` containing:

- Stable plugin identifier and display name.
- Plugin semantic version.
- Exact runtime ABI and engine API versions.
- Required plugin identifiers.
- Required capability bitmask.
- Factory, destroy, load, and unload entry points.

The descriptor and host API use fixed-width integers, C strings, opaque pointers, and function pointers. STL containers, \`std::string\`, C++ ownership objects, and allocator-managed values do not cross the DLL boundary. The plugin must keep descriptor strings and dependency strings valid until the DLL is unloaded.

## Host API and capabilities

The host supplies \`RuntimePluginHostApiV1\` to \`onLoad\`:

| Capability | Granted operations |
|---|---|
| \`RuntimeSystems\` | Register a named system in \`Scene::SystemScheduler\` |
| \`Events\` | Subscribe to named runtime events and publish byte payloads |
| \`SceneRead\` | Read the active world's entity count |
| \`SceneWrite\` | Create entities in the active world |

The host rejects unknown capability bits and any capability not granted by the runtime. Event payloads are copied by the host and limited to 16 MiB. A plugin must check every host API return value.

Named plugin events use the runtime EventBus routing layer: a subscription registers the event name as its route and the owning plugin ID as its target system. Publishing an event name dispatches only to listeners registered for that route; unrelated plugin routes are not invoked. Route subscriptions are removed during plugin cleanup, after callback admission is closed and in-flight callbacks have drained. The same EventBus filtering policy applies before routed listeners execute.

This is capability gating for the exposed host API, **not an OS sandbox**. A native DLL executes with the process privileges and can call operating-system APIs or access process memory. Only load trusted plugin binaries.

## Lifecycle and safe points

1. The host loads the DLL and resolves the descriptor export.
2. The manager validates ABI/API versions, identity, dependencies, and capabilities.
3. The plugin factory creates its private state inside the DLL.
4. \`onLoad\` registers scheduler systems and event callbacks through the host table.
5. The runtime executes registered systems through the normal frame scheduler.
6. Unload closes callback admission, waits for callbacks already in flight, removes event subscriptions, unregisters systems, calls \`onUnload\`, destroys plugin state inside the DLL, then calls \`FreeLibrary\`.

Load, unload, reload, and event-bus rebinding are accepted only at runtime safe points. In \`GameSessionController\`, the manager is available through \`Plugins()\`; load plugins after the game session has started when they require the session's event bus.

Dependencies must already be loaded before a dependent plugin can load. A plugin cannot be unloaded while another loaded plugin depends on it. \`UnloadAll\` removes plugins in reverse load order.

## Reload and fault handling

\`Reload\` unloads the current instance and loads the replacement at a safe point. If replacement loading fails, the manager attempts to reload the previous DLL. Plugin-owned in-memory state is not migrated; the replacement starts with a fresh instance. A plugin with loaded dependents cannot be reloaded until those dependents are removed.

System and event callbacks return \`true\` on success and \`false\` on failure. Callback exceptions are caught by the host. A failed callback marks the plugin unhealthy; before the next frame, \`GameSessionController\` asks the manager to disable that plugin's registered systems and records the failure through \`RuntimeDiagnostics\`. Event callbacks are skipped after the plugin is faulted. Unload still performs full cleanup.

The plugin's factory, destroy, \`onLoad\`, \`onUnload\`, and descriptor export must not throw across the ABI boundary. Update and event callbacks may report failure with their boolean return value; exceptions from those callbacks are caught by the host.

## Current host surface

The first ABI version intentionally exposes only scheduler registration, named byte events, entity-count reads, and entity creation. GPU resources, renderer hooks, arbitrary component access, filesystem access, and OS process isolation are not part of this ABI yet. New host operations require a versioned contract change rather than undocumented access to engine internals.

## Integration test

With the supported Windows/MSVC toolchain, configure with \`-DGPLATFORM_BUILD_TESTS=ON\`. CMake builds \`GPlatformTestRuntimePlugin.dll\` and runs \`GPlatformRuntimePluginTests\`, which exercises real DLL loading, capability rejection, scheduler registration, event delivery, reload, callback fault quarantine, safe-point unload, and post-unload callback removal.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
