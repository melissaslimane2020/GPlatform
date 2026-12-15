# API Contracts

Every public service contract must define:

- Purpose and ownership boundary.
- Inputs, outputs, state transitions, and error types.
- Thread-safety guarantees and required calling thread.
- Cancellation, timeout, retry, and shutdown behavior where applicable.
- Resource ownership, reference lifetime, and disposal semantics.
- Platform support and capability limitations.
- Compatibility and deprecation policy.

Prefer immutable value objects and explicit result/error types. Avoid leaking implementation classes or platform handles through common APIs. Public API changes require compatibility review and contract tests.
