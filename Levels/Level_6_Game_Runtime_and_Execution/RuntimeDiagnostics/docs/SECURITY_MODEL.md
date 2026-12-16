# Security model
The redactor scrubs common key/value patterns and string fields whose names include password, secret or token. It is defense in depth, not a complete DLP system. Avoid logging credentials, personal data, access tokens or raw request bodies. Windows minidumps can contain process memory, credentials and personal data: store them in a restricted directory and apply an explicit retention policy. Text logs and dump files inherit host filesystem ACLs and permissions.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
