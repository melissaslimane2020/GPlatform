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
