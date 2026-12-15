# Command Permission System

The command permission policy is enforced by `CommandPermissionEvaluator` and the
`SceneCommandProcessor::ApplyAuthorized` entry point.

## Roles and capabilities

| Role | Rename | Transform | Create |
|---|---:|---:|---:|
| Viewer | No | No | No |
| Editor | Yes | Yes | No |
| Builder | Yes | Yes | Yes |
| Administrator | Yes | Yes | Yes |

A caller may add explicit capability grants through `granted`. Explicit denials
in `denied` always override both role permissions and explicit grants.

## Target scope

With `restrictEntityScope=true` (the default), commands against an existing
entity are accepted only when its ID appears in `allowedEntityIds`. Commands
after a successful create operation in the same batch target the entity created
by that batch. Set `restrictEntityScope=false` only when the trusted application
policy intentionally grants scene-wide access.

## Execution contract

1. The application supplies a non-empty authenticated `subjectId`, role, grants,
   denials, and entity scope from its trusted session/authorization layer.
2. Conditional statements are resolved and the full command text is parsed.
3. Every operation and target scope is authorized before the mutation pipeline starts.
4. A denied batch is rejected as a whole; no scene mutation is performed.
5. Authorized commands continue through the existing dependency, validation,
   transactional execution, and command-history pipeline.

Example:

```cpp
CommandPermissionContext permission;
permission.subjectId = authenticatedSession.userId;
permission.role = authenticatedSession.commandRole;
permission.allowedEntityIds = authorizationService.EditableEntities(
    authenticatedSession.userId, activeScene);

const auto report = SceneCommandProcessor::ApplyAuthorized(
    instructions, scene, selectedEntity, permission);
```

## Security boundary and integration status

`ApplyAuthorized` is the security-enforced entry point for user-originated
commands. The older `Apply` overloads remain privileged internal APIs for
trusted engine code and must not be exposed directly to untrusted UI, scripts,
plugins, or network clients.

This repository change provides policy evaluation and enforcement at the
command execution boundary. It does not create an authentication provider,
persistent user/role database, network identity validation, or a UI login/role
management screen. The host application must populate the context from its
trusted authentication and authorization service; never construct it from
untrusted command text or client-supplied role fields.
