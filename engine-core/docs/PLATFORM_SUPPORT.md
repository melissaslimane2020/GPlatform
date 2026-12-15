# Platform Support

Target platforms are Android and Desktop, subject to the repository's actual supported toolchains and minimum OS/runtime versions.

Common contracts must not import platform SDK classes. Android and Desktop adapters implement the same contracts while documenting capability differences. Capability detection must report actual runtime support rather than infer it from platform names alone.

For each release, record tested OS/runtime versions, architecture, device constraints, unsupported capabilities, and any fallback behavior. Do not claim cross-platform parity without validation on both targets.
