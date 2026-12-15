# Security model

Secrets must be protected by an operating-system credential facility. Windows uses DPAPI in the platform primitive. Linux, macOS and Android implementations intentionally fail closed until the embedding application supplies Secret Service, Keychain or Android Keystore integration. Plaintext fallback and custom cryptography are prohibited. The text serializer is for non-secret settings only; never store credentials in it.

