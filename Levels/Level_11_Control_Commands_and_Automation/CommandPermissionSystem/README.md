# Command Permission System (System 102)

This directory is the sole authoritative owner of GPlatform command authorization policy, public permission contract, and its tests.

## Roles

| Role | Rename | Transform | Create |
|---|---:|---:|---:|
| Viewer | No | No | No |
| Editor | Yes | Yes | No |
| Builder | Yes | Yes | Yes |
| Administrator | Yes | Yes | Yes |

Explicit grants may add capabilities; explicit denials always override role permissions and grants. Existing-entity operations are scoped to allowedEntityIds by default. Authenticated identity and role must come only from the trusted host session/authentication layer.

## Enforcement boundary

SceneCommandProcessor::ApplyAuthorized is the user-originated command entry point. It resolves conditional statements, parses the complete batch, authorizes every operation and target before mutation, and rejects the batch as a whole on denial. The legacy Apply overloads remain privileged internal APIs and must never be exposed to untrusted UI, scripts, plugins, or network clients.

The policy types and evaluator live here. The command processor remains in SceneManager because it owns command parsing and execution; it includes this module's policy contract rather than maintaining a second policy implementation.

This module does not provide authentication, a persistent user/role database, network identity validation, or a login/role-management UI. The host supplies a trusted CommandPermissionContext.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 11 may depend on systems in Level 11 and all lower levels (Levels 1 through 10). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
