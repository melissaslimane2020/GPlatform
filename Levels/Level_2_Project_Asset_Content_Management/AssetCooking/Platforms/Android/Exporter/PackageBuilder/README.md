# Android Package Builder

Invokes Gradle for the selected build variant and validates the resulting package.

The builder must use argument-safe process invocation, capture stdout/stderr and exit status, support cancellation where the process contract permits it, enforce output-path containment, and produce a structured report. It must not parse success from log text alone: the expected artifact must exist and pass package/signature inspection.
