# Security model
Local typed events are trusted in-process API calls, not a sandbox boundary. Validate payload invariants with EventSchema<T>, cap queue capacity, and avoid embedding secrets in diagnostic messages. The distributed frame codec checks magic, version, declared payload length and configured maximum size.

Distributed Transport and SecurityProvider are injected contracts only. No socket transport, cryptographic handshake, key storage, replay protection, certificate validation or rate limiting is shipped by this core. Do not expose the distributed node to untrusted peers until a reviewed provider implements those controls.
