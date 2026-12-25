# EventBinaryFuzz.cpp — Binary Parser Fuzzing Contract

> **Document type:** Normative target-state specification for the fuzz harness.  
> **Product:** GPlatform  
> **Architecture level:** Level 1 — Foundation  
> **Owning subsystem:** EventBus  
> **Source under specification:** `tests/EventBinaryFuzz.cpp`  
> **Build registration:** `tests/CMakeLists.txt`  
> **Owning build entry point:** `CMakeLists.txt`  
> **Production API:** `include/GPlatform/Events/`  
> **Implementation dependencies:** `src/Distributed/DistributedEventProtocol.cpp`, `src/EventJournal.cpp`, `src/EventOutbox.cpp`, and the envelope/acknowledgement serializers  
> **Language baseline:** C++20  
> **Fuzzing engine:** LLVM libFuzzer  
> **Primary instrumentation:** AddressSanitizer (ASan), with UndefinedBehaviorSanitizer (UBSan) as a separate compatible analysis profile where supported

This document defines the engineering contract that the fuzz harness must satisfy. It describes the intended security, correctness, isolation, and operational properties, not a claim that every requirement is already implemented or that a fuzz campaign has passed. The source, build configuration, parser implementations, and regression tests must converge on this contract.

---

## 1. Mission and security role

`EventBinaryFuzz.cpp` is the coverage-guided adversarial-input boundary for EventBus binary formats. Its purpose is to continuously challenge parsers and durable-record decoders with malformed, truncated, oversized, contradictory, and otherwise hostile byte sequences.

The harness must make parser defects observable as reproducible findings. It must detect, among other defects:

- out-of-bounds reads and writes;
- integer overflow, underflow, and unsafe length arithmetic;
- invalid pointer or span construction;
- use-after-free, double-free, and lifetime violations;
- unbounded or disproportionate allocation;
- parser hangs and pathological CPU consumption;
- undefined behavior and invalid object-state transitions;
- acceptance of malformed or non-canonical encodings;
- inconsistent validation between encode, decode, replay, and recovery paths;
- state corruption caused by partially accepted input;
- filesystem artifacts or cross-input state leakage in persistence-backed fuzz cases.

A fuzz target is not a correctness test that merely checks a few expected return values. It is an executable adversarial specification. A testcase that causes an unexplained crash, sanitizer finding, timeout, abort, or invariant violation is a defect to triage, minimize, preserve, and fix.

### 1.1 What this harness owns

The harness owns:

1. Mapping fuzzer-provided bytes into bounded parser inputs.
2. Invoking the public binary-decoding surfaces that are in scope.
3. Exercising durable journal scanning and Outbox record decoding without bypassing their public ownership boundaries.
4. Enforcing per-input resource ceilings.
5. Isolating each testcase from every other testcase.
6. Keeping the entry point deterministic and free of hidden global state.
7. Providing enough observability for libFuzzer and sanitizers to identify defects.
8. Maintaining a reproducible regression path for every confirmed finding.

### 1.2 What it does not own

The harness must not:

- implement a second copy of a production parser;
- change production validation rules merely to make fuzz inputs pass;
- interpret application payloads as domain objects unless a public serializer explicitly owns that format;
- depend on Level 2–10 systems, editor state, project files, network services, or user data;
- perform real network communication;
- use production credentials, secrets, or live service endpoints;
- turn expected parser rejection into a test failure;
- catch and suppress sanitizer failures, assertions, aborts, or unexpected exception classes;
- convert arbitrary parser failures into successful fuzz iterations;
- claim that code was fuzzed merely because the executable compiled.

The harness must remain a consumer of EventBus public APIs and test-only fixtures. Production parser ownership remains with the relevant EventBus implementation.

---

## 2. Ownership and dependency boundaries

| Concern | Owner | Harness relationship |
|---|---|---|
| Frame wire format | Distributed protocol API and implementation | Supplies arbitrary frame bytes to `DecodeFrame`. |
| Event envelope format | Distributed event-envelope serializer | Supplies arbitrary encoded envelopes to `DecodeEventEnvelope`. |
| Processing acknowledgement format | Acknowledgement serializer | Supplies arbitrary acknowledgement bytes to `DecodeAcknowledgement`. |
| Journal record framing, sequence, CRC, and recovery | `EventJournal` | Exercises constructor recovery and streaming `Replay` against hostile journal bytes. |
| Outbox record schema and state reconstruction | `EventOutbox` | Exercises Outbox decoding through journal replay and public queries. |
| Fuzz runtime and corpus management | LLVM libFuzzer | Calls the one required C entry point and mutates corpus inputs. |
| Build flags and executable registration | EventBus CMake files | Builds an isolated, opt-in fuzz executable. |
| Deterministic serializer properties | `EventBinaryPropertyTests.cpp` | Complements fuzzing with explicit round-trip and boundary assertions. |
| Test ownership policy | `Levels/TEST_OWNERSHIP.md` | Keeps the target inside its owning EventBus subsystem. |

The harness must link the exported `GPlatform::Events` target. It must not compile private production source files a second time, duplicate serializer logic, or introduce a parallel library with subtly different compile definitions.

No dependency on a higher GPlatform level is permitted. No production library behavior may be enabled only for fuzzing unless that behavior is an explicitly documented test seam.

---

## 3. Required fuzz entry-point contract

The executable must export exactly the libFuzzer-compatible entry point:

```cpp
extern "C" int LLVMFuzzerTestOneInput(
    const std::uint8_t* data,
    std::size_t size);
```

The entry point must:

- accept every byte sequence, including a zero-length input;
- never assume `data` is non-null when `size == 0`;
- never dereference the input when its size is zero;
- construct spans only from valid pointer/length pairs;
- avoid retaining pointers, references, spans, or iterators beyond the current invocation;
- avoid mutable global state that changes parser behavior across invocations;
- return normally for all inputs that are validly rejected by a parser;
- allow genuine crashes, sanitizer reports, failed invariants, and unexpected exceptions to remain visible to libFuzzer;
- avoid nondeterministic behavior that prevents reproducing a minimized testcase.

The entry point must have a single, easy-to-audit control flow. Helpers may divide independent parser domains, but every helper must have an explicit input bound and a documented cleanup/lifetime contract.

### 3.1 Input-size admission

A hard maximum input length must be enforced before any input-derived allocation, file write, conversion to a narrower integer type, or parser invocation.

The limit must be a named constant with one authoritative value. The default ceiling for this target is **1 MiB per testcase**, unless a deliberate format-specific campaign defines a lower limit. Inputs above the ceiling must be rejected by the harness without allocation or filesystem activity.

The harness must not cast `size_t` to `std::streamsize`, `uint32_t`, or another narrower type before proving the value is representable. Every size addition and multiplication must be checked before use. A parser's own maximum argument is not a substitute for harness-side admission control.

### 3.2 Independent parser invocations

Each input should be offered independently to each applicable decoder. A decoder's failure must not prevent unrelated decoder coverage unless continuing would violate a documented safety boundary.

Output objects must begin in known, valid states. The harness must not reuse a partially modified output object from one parser invocation as the initial state for another parser.

For decoders that return a boolean, both success and failure paths are expected. On success, the harness should validate safe postconditions that are part of the public API, such as payload span bounds and internally consistent decoded lengths. On failure, it should not assume output parameters were left unchanged unless that guarantee is explicitly part of the API contract.

---

## 4. Binary formats and mandatory attack surfaces

The fuzz campaign must cover the following surfaces. The format owner remains authoritative for exact byte layout and compatibility rules.

### 4.1 Distributed transport frame

Target: `Distributed::DecodeFrame`.

The current public protocol declares a fixed 24-byte frame header and a bounded payload. The decoder is responsible for validating the frame magic, protocol version, nonzero sequence, declared payload length, maximum total frame size, exact input-length agreement, and payload checksum.

Fuzz cases must cover:

- empty input and every prefix shorter than the fixed header;
- exact header length with no payload;
- valid frames with empty and non-empty payloads;
- every truncation boundary of a valid frame;
- trailing bytes beyond the declared payload;
- declared payload lengths smaller or larger than the actual payload;
- zero sequence and boundary sequence values;
- invalid magic and unsupported protocol versions;
- arbitrary flags and reserved-bit combinations;
- checksum mismatch, checksum-preserving payload mutations, and all-zero/all-one data;
- values around the configured maximum frame size;
- length arithmetic near integer boundaries;
- repeated decoding with different output objects and with deliberately pre-populated output objects.

A valid decode must expose a payload span wholly contained within the original input buffer. It must not allocate or copy the payload unless the API explicitly promises ownership.

### 4.2 Distributed event envelope

Target: `Distributed::DecodeEventEnvelope`.

The envelope decoder must be challenged with every supported historical version, malformed version values, truncated fixed fields, truncated length-prefixed strings, invalid string lengths, missing payload-length fields, payload-length mismatch, trailing bytes, and invalid semantic fields.

Required semantic dimensions include:

- nonzero event identity;
- nonzero event sequence;
- nonzero schema version;
- non-empty event type;
- bounded strings and payload;
- supported envelope version;
- valid priority and classification ranges;
- exact consumption of the input;
- version-specific field presence and defaults;
- compatibility of older valid encodings with the current decoder.

Each length-prefixed string must be tested at its minimum, maximum accepted length, and one byte above the maximum. Include embedded NUL bytes, non-ASCII bytes, control bytes, and strings that are valid byte sequences but invalid under any documented higher-level semantic constraint.

The decoder must reject malformed input without reading beyond the supplied span. It must not accept a valid prefix while silently ignoring trailing attacker-controlled bytes.

### 4.3 Processing acknowledgement

Target: `Distributed::DecodeAcknowledgement`.

The acknowledgement decoder must be tested independently from event-envelope decoding. Its attack corpus must include all truncation points, invalid enum values, zero identity or sequence, overlong peer/partition/consumer identifiers, unsupported versions, extra trailing bytes, and contradictory field combinations.

A valid acknowledgement must preserve the exact event identity, sequence, peer, partition, consumer, and acknowledgement kind. The fuzz harness must not infer that a syntactically valid acknowledgement is authorized or trustworthy; authentication and remote acknowledgement authority belong to the distributed security and delivery layers.

### 4.4 EventJournal scanner and recovery

Targets: `EventJournal` construction, `Replay`, and the journal record scanner.

The journal is a persistent binary format, not an arbitrary byte blob that may be silently repaired. Fuzzing must distinguish:

- a demonstrably incomplete final header or final record;
- a complete record with invalid magic or version;
- empty record type;
- oversized declared payload;
- non-contiguous sequence;
- checksum mismatch;
- complete records followed by a torn tail;
- valid records with arbitrary payload bytes;
- files at and around the maximum file-size boundary;
- valid headers whose declared record size overflows or exceeds remaining file bytes;
- visitor rejection and early replay termination;
- malformed input that must be rejected rather than truncated as recoverable tail damage.

A journal checksum is an integrity check against accidental corruption, not an authentication mechanism. The fuzz contract must not treat a matching CRC as proof that a payload is trusted.

Recovery must preserve the original bytes before modifying an incomplete tail. The harness must inspect the recovery report and validate the resulting journal state where the public contract allows it. A complete corrupt record must not be reclassified as an incomplete tail merely to make recovery succeed.

The scanner must remain streaming and bounded. It must not materialize the entire journal or create a second payload-sized checksum buffer. The harness must exercise large-but-admissible records without making the fuzzer's ordinary iteration cost unbounded.

### 4.5 EventOutbox record decoder and state reconstruction

Target: `EventOutbox` replay and public state queries.

The Outbox decoder must be exercised through a valid journal envelope containing attacker-controlled Outbox record payload bytes. This deliberately separates two layers:

1. EventJournal validates the physical record envelope, sequence, and checksum.
2. EventOutbox validates its own record kind, payload structure, version, lengths, identities, and state transitions.

The campaign must cover malformed `OutboxPut` payloads, malformed ACK/tombstone records, retry metadata records, expiration records, unknown record kinds, invalid versions, duplicate identities, conflicting identities, and impossible state transitions. It must also cover valid records that reconstruct pending entries and retained identity state.

A second, independent campaign must mutate raw journal bytes so that the EventJournal framing and Outbox payload decoder are both challenged. Fuzzing only arbitrary Outbox payloads inside a newly generated valid journal does not cover raw journal framing; fuzzing only raw journal bytes does not guarantee deep Outbox payload coverage.

The harness must not confuse storage setup failures with parser rejection. It must report unexpected filesystem failures distinctly, and it must not silently convert every exception into an ordinary rejected input.

---

## 5. Testcase isolation and filesystem safety

Persistence-backed fuzzing must be isolated at the testcase level. A testcase must never read, overwrite, delete, or reuse a developer's real EventBus journal, Outbox, backup, lock, or project data.

### 5.1 Unique temporary paths

Every testcase that touches disk must receive a unique directory or unique path derived from a process-unique component and a monotonic per-process sequence. The uniqueness scheme must be safe under:

- repeated calls in one libFuzzer process;
- multiple fuzz worker processes;
- parallel fuzz jobs using the same temporary root;
- interrupted or crashed fuzz executions;
- paths containing spaces or platform-specific characters.

A timestamp alone is not a uniqueness guarantee. A process-local counter alone is not sufficient across processes. Prefer a unique per-run temporary root with per-input child names, or an equivalent collision-resistant scheme.

### 5.2 RAII cleanup

Temporary files, sidecar lock files, backup files, and temporary directories must be owned by a scope-bound cleanup object. Cleanup must run on normal return and C++ exception unwinding.

Cleanup must be best-effort and non-throwing. It must not hide the original parser failure. Cleanup errors should be surfaced through a controlled diagnostic mechanism when they indicate persistent artifact leakage.

The cleanup contract must account for all artifacts that the production storage layer can create, including:

- the journal file;
- the `.lock` sidecar;
- recovery backups;
- staging files used by rewrite/restore;
- Outbox maintenance or compaction artifacts, if those paths are exercised.

The harness must never delete an artifact unless it can prove that the path belongs to its own testcase.

### 5.3 File I/O validation

Every temporary file open, write, flush, close, and read must be checked. A short write or failed open is not a malformed-input finding. It is a harness/environment failure and must be reported distinctly.

Before constructing a journal from fuzz bytes, the harness must confirm that the exact intended bytes were written. It must not continue with a truncated fixture and then attribute the result to the parser.

Use binary mode. Do not depend on the process working directory. Do not leave persistent artifacts in the repository tree.

---

## 6. Exception and failure classification

The harness must preserve the distinction between expected rejection and unexpected defects.

| Outcome | Required treatment |
|---|---|
| Decoder returns `false` for malformed bytes | Normal fuzz outcome. |
| Decoder returns `true` for a valid encoding | Normal fuzz outcome, followed by safe invariant checks. |
| Documented format/recovery exception for invalid input | Normal only when the API explicitly documents that exception for that condition. |
| Unexpected `std::exception` | Must remain visible as a finding or explicit harness failure. |
| Unknown exception | Must not be swallowed. |
| ASan/UBSan finding, assertion, abort, or signal | Must terminate the testcase and remain visible to libFuzzer. |
| Timeout or excessive resource use | Must be captured by configured fuzzer limits and triaged. |
| Temporary filesystem failure | Harness/environment failure, not silently treated as parser rejection. |

Broad catch blocks around parser and storage operations are prohibited because they can hide real implementation defects. Catch only the exact documented exception type at the narrowest operation where that exception is an expected malformed-input result. Do not catch and ignore `std::bad_alloc`, `std::length_error`, or generic `std::exception` as ordinary input rejection.

If a production API reports errors through an error string or status value, the harness must inspect the result without turning the diagnostic into an assertion that all malformed inputs must produce one particular message.

---

## 7. Resource budgets and fuzz-runtime behavior

Fuzzing must be aggressive against parser state while remaining bounded at the harness boundary.

Required controls:

- one maximum testcase size, enforced before all work;
- format-specific maximum decoded lengths passed to public APIs;
- bounded temporary file size and bounded number of files per testcase;
- no unbounded loops driven by unvalidated input fields;
- no sleeps, network calls, external process launches, or interactive prompts;
- no unbounded accumulation of decoded objects across iterations;
- no global caches that grow with the number of inputs;
- no hidden background threads started by the harness;
- deterministic teardown before the next testcase;
- configured per-input timeout and process memory limit in the fuzz invocation.

The 1 MiB input ceiling is a harness policy, not a claim that every production format has a 1 MiB maximum. The EventJournal's own documented record/file limits and the distributed protocol's configured frame limits remain authoritative for production parsing. The harness should use additional targeted boundary tests for large production limits rather than trying to allocate the largest legal production record on every fuzz iteration.

---

## 8. Coverage strategy and corpus design

The corpus must contain both valid seeds and malformed seeds. Starting with random bytes alone is insufficient because structured parsers may reject almost every input before reaching meaningful internal states.

### 8.1 Seed families

Maintain small, minimized seed families for:

1. Valid empty-payload frame.
2. Valid frame with representative payload.
3. Valid envelope for every supported envelope version.
4. Valid acknowledgement for every supported acknowledgement kind.
5. Valid empty journal.
6. Valid journal with one record.
7. Valid journal with multiple contiguous records.
8. Valid journal containing an Outbox Put record.
9. Valid journal containing ACK and tombstone transitions.
10. Incomplete final journal header.
11. Incomplete final journal payload.
12. Invalid magic/version/checksum/sequence examples.
13. Boundary-length strings and payloads.
14. Unknown record type and unknown version examples.

Seeds must be generated by the production encoders where possible, then deliberately mutated. Handwritten seeds are appropriate for invalid headers that the production encoder correctly refuses to create.

### 8.2 Dictionaries and structure-aware mutation

A libFuzzer dictionary may include stable format constants and record discriminators, such as frame magic bytes, envelope magic bytes, journal magic bytes, version encodings, and known Outbox record names. Dictionary entries must be derived from the actual format implementation and updated when the format changes.

A custom mutator or structure-aware generator may be introduced only when it preserves a simple, auditable relationship to the production format. It must not become a second parser or silently repair invalid inputs before they reach the target.

### 8.3 Coverage goals

Track coverage by parser family, not only total line coverage:

- frame header validation and payload checksum;
- envelope version branches and each length-prefixed field;
- acknowledgement enum and identity validation;
- journal header, record body, CRC, sequence, torn-tail, and recovery branches;
- Outbox record kinds, compatibility paths, and state-transition validation;
- failure and cleanup paths.

A campaign is not complete merely because libFuzzer ran for a duration. Record corpus provenance, duration, executions, coverage growth, sanitizer configuration, compiler version, platform, and any unresolved findings.

---

## 9. Relationship to deterministic tests

Fuzzing complements, but never replaces, deterministic contract tests.

### `EventBinaryPropertyTests.cpp`

This test owns repeatable encode/decode properties, round-trip equivalence, truncation rejection, checksum mutation, and selected size boundaries for frames, envelopes, acknowledgements, journal records, and Outbox persistence.

Every bug found by fuzzing that can be represented as a stable input must become a deterministic regression test in the owning test suite. The regression must assert the expected public behavior, not merely that the fuzzer no longer crashes.

### Related EventBus suites

- `EventJournalTests.cpp`: journal recovery, append, replay, integrity, and storage guarantees.
- `EventOutboxTests.cpp`: Outbox admission, replay, identity, acknowledgement, retry metadata, retention, and compaction.
- `DistributedEventTests.cpp` and `DistributedReliabilityTests.cpp`: distributed protocol, peer state, acknowledgement, and reliability integration.
- `DistributedSecurityProviderTests.cpp`: cryptographic authentication, tamper detection, and security-provider behavior.

Do not move these responsibilities into the fuzz harness. The fuzzer explores input space; deterministic tests preserve known contract examples and regressions.

---

## 10. Build-system contract

The fuzz target is opt-in and must remain separate from ordinary unit tests and production builds.

The owning EventBus build must expose:

- `GPLATFORM_EVENTS_BUILD_FUZZERS=ON` to request the fuzz executable;
- Clang with libFuzzer support as a hard toolchain requirement;
- the fuzzer runtime and AddressSanitizer on the fuzz executable;
- `-fno-omit-frame-pointer` where supported;
- a clear configuration error when the requested compiler or sanitizer combination is unsupported;
- no implicit enabling of the ordinary unit suite;
- no registration as an ordinary CTest test, because libFuzzer is a long-running interactive campaign executable rather than a deterministic one-shot test.

The current CMake architecture intentionally rejects combining the fuzzer option with the module's generic sanitizer selector. The fuzzer target owns its ASan/libFuzzer instrumentation. Preserve this separation unless a future compiler-specific configuration proves a compatible alternative.

### 10.1 Example configuration

From the repository root, using a Clang toolchain that includes libFuzzer:

```sh
cmake -S . -B build-eventbus-fuzz \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DGPLATFORM_EVENTS_BUILD_FUZZERS=ON \
  -DGPLATFORM_EVENTS_BUILD_TESTS=OFF \
  -DGPLATFORM_EVENTS_SANITIZER=NONE

cmake --build build-eventbus-fuzz --target EventBinaryFuzz --config RelWithDebInfo
```

The exact generator, compiler path, and configuration may vary by platform. Do not assume that a system's default `clang++` includes libFuzzer; verify the compiler runtime installation.

### 10.2 Example campaign

Use a writable corpus directory outside the source tree:

```sh
mkdir -p /tmp/gplatform-eventbus-corpus
./build-eventbus-fuzz/Levels/Level_1_Foundation/EventBus/tests/EventBinaryFuzz \
  /tmp/gplatform-eventbus-corpus \
  -max_len=1048576 \
  -timeout=10 \
  -rss_limit_mb=2048
```

The executable path depends on the selected CMake generator and configuration. For multi-configuration generators, use the generated configuration subdirectory where applicable.

Do not commit generated crash artifacts, automatically growing corpora, profiling output, or temporary journals into the production source tree. Promote only reviewed, minimized regression seeds to the repository's explicitly designated test-data location.

---

## 11. Findings, minimization, and regression workflow

Every finding must be handled as an engineering defect, not discarded as random noise.

1. Preserve the original crashing input and the exact command line.
2. Record compiler, libFuzzer, sanitizer, OS, architecture, and build configuration.
3. Re-run the input in isolation to confirm reproducibility.
4. Minimize the input with libFuzzer's minimization support.
5. Identify the owning parser and the violated invariant.
6. Fix the production parser or its resource/lifecycle boundary.
7. Add a deterministic regression test to the owning suite.
8. Keep a minimized seed when it adds lasting coverage or protects a security boundary.
9. Re-run the relevant deterministic tests and a bounded fuzz campaign.
10. Document any remaining limitation or platform-specific behavior.

A crash must not be “fixed” by swallowing an exception, increasing the timeout without analysis, excluding the input class, or weakening validation. A finding may be classified as an environment issue only with evidence that the parser did not violate its contract.

---

## 12. Security and privacy requirements

- Use synthetic data only. Never seed the corpus with real project contents, customer data, authentication proofs, private keys, tokens, or production payloads.
- Do not log raw fuzz input by default. Crash artifacts should be access-controlled because they may contain attacker-controlled content.
- Do not write testcase bytes to a path supplied by the input.
- Do not follow symlinks or use input-controlled directory names for temporary storage.
- Do not expose secrets or raw payloads in diagnostics.
- Keep generated artifacts outside the repository and clean them after use.
- Treat journal and Outbox files as untrusted even when their CRCs are valid.
- Keep the fuzzer offline. No live TCP peers or external services are required.
- Ensure fuzz workers cannot mutate shared developer data or one another's temporary files.

---

## 13. Acceptance criteria

The harness is ready for sustained use only when all of the following are true:

- [ ] The libFuzzer entry point accepts empty and arbitrary byte sequences safely.
- [ ] The maximum input size is enforced before any input-derived work.
- [ ] Frame, envelope, and acknowledgement decoders are independently exercised.
- [ ] Journal raw framing, recovery, replay, and checksum paths are exercised.
- [ ] Outbox payload decoding is reached through valid journal records as well as malformed raw journal inputs.
- [ ] Every testcase has isolated temporary state and scope-bound cleanup.
- [ ] File operations are checked and failures are classified accurately.
- [ ] Expected malformed-input rejection is distinguished from unexpected exceptions and crashes.
- [ ] No broad catch block hides parser defects or sanitizer findings.
- [ ] ASan is active for the fuzz executable and the fuzzer runtime is correctly linked.
- [ ] Fuzzing remains opt-in and is not registered as a normal CTest case.
- [ ] Valid seeds reach deep parser states; malformed seeds cover boundary and corruption states.
- [ ] Confirmed findings become deterministic regression tests.
- [ ] A bounded campaign completes without unexplained crashes, sanitizer reports, timeouts, or leaked artifacts.
- [ ] Campaign metadata and unresolved findings are recorded.
- [ ] No generated corpus, crash artifact, journal, or backup is accidentally committed.

A checked box must be supported by an actual build, test, or campaign result. Documentation alone does not satisfy an acceptance criterion.

---

## 14. Maintenance rules

Update this specification whenever any of the following changes:

- a binary format's magic, version, field order, length encoding, checksum, or compatibility policy;
- a parser's public signature or maximum-size contract;
- EventJournal recovery, record limits, or physical layout;
- Outbox record kinds, payload encoding, identity retention, or state transitions;
- fuzzer input limits, target composition, instrumentation, or corpus layout;
- CMake option names, compiler requirements, or target registration.

Every update must identify the production owner, the changed parser surface, the required seed/regression updates, and the verification evidence. Do not document a future capability as currently available.

## 15. Final engineering principle

The fuzz harness must be a narrow, deterministic, isolated adversarial client of the real EventBus parsers. It must maximize the chance that malformed bytes reach meaningful validation states while minimizing harness complexity, hidden state, filesystem side effects, and false negatives.

**A parser rejection is an ordinary result. A memory-safety violation, undefined behavior, unbounded resource use, corrupted persistent state, or hidden failure is not.**
