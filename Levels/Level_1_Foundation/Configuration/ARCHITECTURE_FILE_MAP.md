# Architecture file map

| Area | Files | Responsibility |
|---|---|---|
| Public API | include/GPlatform/Configuration | Types, service, schema, storage, migration, events |
| Core | src/Core | Revisioned service and atomic transactions |
| Values | src/Values | Typed value helpers |
| Serialization | src/Serialization | Stable scalar format and parser |
| Persistence | src/Persistence, storage | Store contract, memory store, atomic writer |
| Transactions | src/Transactions | Transaction translation unit |
| Recovery | src/Recovery | Primary/backup parse recovery |
| Diagnostics | src/Diagnostics | Diagnostic data contract |
| Security | src/Security, platform | Secret protection boundary and platform primitives |
| Tests | tests | Unit-level API and round-trip checks |
| Examples | examples | Minimal consumer |
| Schemas / Tools | schemas, tools | Interchange schema and offline format validator |

