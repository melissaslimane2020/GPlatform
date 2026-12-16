# System 96 — Architecture File Map

| Area | Authoritative file |
|---|---|
| Style data and visual states | `include/GPlatform/Editor/WidgetStyleTypes.hpp` |
| Style state/resolution engine | `include/GPlatform/Editor/WidgetStylingEngine.hpp`, `src/WidgetStylingEngine.cpp` |
| Native Win32 adapter | `include/GPlatform/Editor/Win32WidgetStylingAdapter.hpp`, `src/Win32WidgetStylingAdapter.cpp` |
| Engine tests | `tests/WidgetStylingEngineTests.cpp` |
| Win32 adapter tests | `tests/Win32WidgetStylingAdapterTests.cpp` |
| Build target | `CMakeLists.txt` |

Theme palette and metric definitions remain owned by System 93 in `../ThemeSystem/`; System 96 consumes them without duplicating them.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 10 may depend on systems in Level 10 and all lower levels (Levels 1 through 9). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
