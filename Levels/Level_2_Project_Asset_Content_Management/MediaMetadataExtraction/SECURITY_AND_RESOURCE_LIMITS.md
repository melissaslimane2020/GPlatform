# Security and Resource Limits

## Enforced by the current extraction entry point

- Rejects empty and missing paths.
- Opens the source read-only with a restrictive Windows share mode held for the provider call.
- Rejects non-disk objects, directories and final-component reparse points.
- Reads source size from the open handle and rejects inputs above maximumInputBytes.
- Reads only a fixed 16-byte prefix for signature routing.
- Bounds WIC metadata enumeration, native PROPVARIANT conversion and string fallback with fixed-size buffers; bounds Media Foundation stream inventory, typed/legacy tag counts, provenance field count, ordinary tag value size, aggregate retained metadata/provenance bytes and binary ICC profile size.
- Does not execute scripts/macros, invoke a shell, fetch external resources, or write source media.
- Does not calculate SHA-256; AssetRegistry remains the content-identity owner.
- Rejects caller budgets above hard ceilings: 4 GiB input, 64 MiB retained metadata, 4096 tags/streams, 8192 provenance fields, 1 MiB per ordinary tag value and 4 MiB ICC profile.
- Keeps provider implementation behind a private translation unit.

## Important limitations

- WIC and Media Foundation reopen the path internally. The held read-only handle prevents ordinary concurrent write/delete opens, but does not provide a general project-root containment policy.
- Reparse-point detection applies to the opened final path component. A project-root-aware canonical path policy is not part of this API yet.
- Signature inspection is routing, not full container validation.
- Provider calls are synchronous. Cancellation is cooperative before provider invocation, between WIC tag and Media Foundation stream operations, and while applying result limits. A blocked WIC/MF call cannot currently be preempted.
- maximumDuration reports a provider duration overrun after return; it is not a hard timeout.
- Stream-count bounds, complete aggregate decoder-internal allocation bounds, source-change race fixtures and hostile-media fuzzing remain outstanding.
- Sensitive metadata redaction (GPS, personal names, device identifiers) is not implemented.
- Provider-specific COM/MF concurrency/lifecycle qualification remains pending.

## Release qualification required

Run the module tests and full Windows/MSVC build; validate representative positive and malformed media fixtures; test symlink/reparse and file-sharing behavior; add stream/tag exhaustion fixtures; run fuzzing and sanitizer coverage; and record actual resource/latency measurements. Do not mark the provider support matrix verified before these checks pass.


## Per-stream duration scan budget

Media Foundation stream duration measurement reads samples independently per stream and stops after at most 1,000,000 `ReadSample` calls per stream. If the cap is reached before end-of-stream, the extraction result is marked truncated and that stream's partial duration is not published. Cancellation is checked between calls. A single synchronous Media Foundation call cannot be forcibly interrupted by this loop-level budget.
