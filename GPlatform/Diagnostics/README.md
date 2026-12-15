# GPlatform Diagnostics
Standalone C++20 diagnostics library: bounded asynchronous logging, console/file/rotating/debugger/memory sinks, secret redaction, metrics, trace spans, CPU scope profiling, health checks, exporters and textual crash reports.

Build independently:
```sh
cmake -S GPlatform/Diagnostics -B build/diagnostics -DGPLATFORM_DIAGNOSTICS_BUILD_TESTS=ON
cmake --build build/diagnostics
ctest --test-dir build/diagnostics --output-on-failure
```
Requires a C++20 compiler and Threads. Include `GPlatform/Diagnostics/Diagnostics.hpp` and link `GPlatform::Diagnostics`.

Call `DiagnosticsRuntime::Start()` before using the singleton logger, and `Stop()` before host shutdown. Native minidump capture is explicitly unsupported in this release; the API returns `DiagnosticError::Unsupported` rather than writing a fake dump.
