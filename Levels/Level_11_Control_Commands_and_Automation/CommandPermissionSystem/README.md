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
