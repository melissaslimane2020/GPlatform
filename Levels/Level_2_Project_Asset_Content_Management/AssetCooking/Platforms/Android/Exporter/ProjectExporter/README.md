# Project Exporter

Responsibilities:
- accept an immutable project/export snapshot from existing Level 2 contracts;
- validate project identity, entry scene, runtime configuration, and export profile;
- construct a versioned Android export manifest;
- coordinate asset cooking and runtime artifact selection;
- stage the generated Android project atomically;
- preserve source project data and report all unsupported features.

Must not depend on Level 6 implementation or Level 10 UI. Runtime requirements are represented by versioned identifiers/capabilities in the export manifest.
