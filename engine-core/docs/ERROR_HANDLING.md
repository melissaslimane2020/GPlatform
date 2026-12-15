# Error Handling

Use typed, actionable errors at service boundaries. Preserve causal exceptions and diagnostic context without exposing secrets or sensitive file contents.

Define which failures are recoverable, retryable, fatal to a subsystem, or fatal to the runtime. Retries require bounded attempts and backoff; cancellation must not be reported as an unexpected failure.

Logs and diagnostic reports should include stable error codes, operation context, and recovery guidance when known. Never swallow failures or convert them into success-shaped defaults.
