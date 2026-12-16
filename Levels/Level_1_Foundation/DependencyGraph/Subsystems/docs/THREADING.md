# THREADING

Registry, metrics and diagnostics are synchronized. Lifecycle transitions are serialized. Callbacks run on the caller thread; no unsafe implicit parallel startup.
