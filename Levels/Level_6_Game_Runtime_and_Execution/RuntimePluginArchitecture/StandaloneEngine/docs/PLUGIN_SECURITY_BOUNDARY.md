# Plugin security boundary

## Default-deny execution policy

The Engine does not provide an operating-system sandbox for native C++ plugins.
A native module loaded with `dlopen` or `LoadLibrary` executes inside the Engine
process with the Engine process identity. It can read or write process memory,
call arbitrary operating-system APIs, create threads, and bypass the Engine's
capability checks. A capability allowlist is authorization policy, not isolation.

For that reason, `PluginSecurityPolicy::allow_in_process_execution` defaults
to `false`. The PluginManager rejects loading before opening the dynamic
library unless an operator explicitly enables this unsafe compatibility mode.
Enabling it is appropriate only for code that is independently trusted and
whose exact binary hash is pinned. A trusted directory or a matching hash is
not a sandbox and does not make third-party code safe.

## Existing validation order and limitations

When the unsafe in-process mode is explicitly enabled, the manager validates
the canonical path, regular-file status, trusted root, write permissions,
binary size, and SHA-256 before loading the library. It then validates the ABI
descriptor and factory exports. Plugin capability declarations are obtained
through plugin code and checked against the host allowlist before `on_load`,
but only after the module has been mapped and its factory/metadata methods have
executed. Therefore this check cannot protect the host from a malicious native
module and must not be described as a pre-execution sandbox boundary.

The ABI descriptor is a compatibility check, not a security boundary. A
malicious or malformed module can still crash or corrupt the host while
executing an exported function. Hash pinning also has a filesystem
time-of-check/time-of-use limitation because the current loader validates a
path and subsequently opens it by path rather than loading from an immutable,
already-verified file handle.

## Required architecture for untrusted extensions

Untrusted native extensions must remain disabled until a separate worker
process protocol is implemented. That worker must:
- receive only a versioned, length-bounded, pointer-free IPC message format;
- run under a distinct low-privilege OS identity where supported;
- receive an explicit filesystem and network policy (deny by default);
- have CPU, memory, process-count, and wall-clock limits;
- use OS-enforced isolation (for example Linux namespaces/seccomp or Windows
  restricted token plus Job Object; platform-specific hardening is required);
- validate every IPC message, reject unknown versions/opcodes, and bound all
  allocations before parsing;
- be killable and restartable without taking down the Engine process.

Until those controls exist and are tested on each target OS, the Engine makes
no claim that arbitrary third-party native plugins are sandboxed. The current
safe behavior is to refuse them by default.

## GPlatform level architecture and canonical placement

- **Dependency direction:** Level 6 may depend on systems in Level 6 and all lower levels (Levels 1 through 5). No level may depend on a higher level.
- **Same-level dependencies:** permitted only through documented public contracts and must remain acyclic.
- **Upward impact:** this level publishes capabilities consumed by higher levels. Changes to its contracts can directly affect every higher-level consumer; document compatibility, versioning, migration, and verification impact.
- **Lower-level ownership:** lower levels provide capabilities through their own public APIs/events and never acquire dependencies on this level.
- **Canonical location:** this system and future additions belonging to it must live under this level's directory within `Levels/`, in the owning module. Do not create a parallel authoritative copy.
- **Truthful status:** distinguish implemented and integrated behavior from planned, partial, placeholder, or unverified work.
