# Security Model

Security controls apply at trust boundaries: plugin loading, external assets, file access, serialized input, and user-provided commands or scripts.

Validate untrusted input, constrain file/resource access to authorized roots, and avoid executing arbitrary code from assets. Plugin isolation must not be claimed unless a real sandbox exists; an interface or permission enum is not a security boundary.

Do not log credentials, tokens, private paths, or sensitive payloads. Define threat assumptions and audit sensitive operations.
