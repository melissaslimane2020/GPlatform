# Architecture

- **Values / Paths:** typed variant values and validated dotted paths.
- **Schema / Validation:** declared type, required, numeric-bound and default metadata.
- **Service / Transactions:** mutex-protected revisioned state; batch updates are validated before publication.
- **Layers / Resolver / Profiles:** explicit precedence, with later layers overriding earlier ones.
- **Serialization / Persistence:** deterministic scalar interchange format and pluggable store interface.
- **Notifications:** callbacks are copied under lock and invoked after releasing it.
- **Recovery:** tries primary then backup and accepts only parseable content.
- **Security:** OS-backed secret protection only; unsupported adapters fail closed.

The library is independent of legacy root-level configuration code. No root CMake files or existing configuration sources are modified by this module.

