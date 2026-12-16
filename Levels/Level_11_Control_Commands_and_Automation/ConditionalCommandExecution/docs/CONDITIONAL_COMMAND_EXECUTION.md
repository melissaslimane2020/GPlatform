# Conditional Command Execution

The scene command processor evaluates conditional blocks before parsing or mutating the world. Only the selected branch is sent to the existing parser, dependency graph, validator, and transactional executor. Conditions are read-only and are evaluated against the scene state at the start of the batch.

## Syntax

```text
IF entity.exists AND transform.position.x >= 0
    move x=2
ELSEIF scene.entity_count > 3
    move x=4
ELSE
    move x=0
ENDIF
```

Nested blocks are supported up to 32 levels. Each block requires one `ENDIF`; at most one `ELSE` is allowed, and `ELSEIF` cannot appear after `ELSE`. A malformed expression, unknown variable, unmatched directive, or missing `ENDIF` rejects the complete batch before scene mutation.

## Condition language

- Boolean operators: `AND` / `&&`, `OR` / `||`, `NOT` / `!`.
- Comparisons: `==`, `!=`, `>`, `>=`, `<`, `<=`.
- Parentheses and quoted string literals.
- Variables: `entity.exists`, `selected.exists`, `entity.name`, `scene.entity_count`.
- Transform variables: `transform.position.x/y/z`, `transform.rotation.x/y/z`, and `transform.scale.x/y/z`.

Unknown identifiers and invalid type comparisons are errors rather than silently false conditions. All branches are resolved before the command parser, validator, dependency graph, and execution transaction run. A valid batch whose branches all evaluate false is a successful no-op and does not dirty the scene.

## Safety and behavior

- Conditions cannot mutate the scene.
- Branch evaluation uses the selected entity and a read-only snapshot of its current values.
- Only active branch commands are parsed and executed.
- Existing command validation and all-or-nothing rollback remain in force for the selected commands.
- Conditional nesting is limited to 32 levels.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 11 may depend on systems in Level 11 and all lower levels (Levels 1 through 10). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
