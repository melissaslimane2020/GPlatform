# DistributedSecurityProviderTests.cpp — Distributed Security Provider Test Contract

> **Document type:** Normative target-state specification for the test source.
> **Owning level:** Level 1 — Foundation.
> **Owning system:** EventBus / Distributed Events / Security.
> **Test source:** `Levels/Level_1_Foundation/EventBus/tests/DistributedSecurityProviderTests.cpp`.
> **Companion specification:** `Levels/Level_1_Foundation/EventBus/tests/DistributedSecurityProviderTests.cpp.README.md`.
> **Build target:** `DistributedSecurityProviderTests`.
> **CTest identity:** `GPlatform.Events.DistributedSecurityProviderTests`.
> **Production dependency:** `GPlatform::Events`.
> **Language baseline:** C++20.
> **Cryptographic dependency:** OpenSSL 3.x, through the production EventBus target.

This document defines what the test **must prove** when complete. It is a normative verification contract, not a statement that every listed scenario is already implemented or has passed on every supported platform.

## 1. Mission and security guarantee

`DistributedSecurityProviderTests.cpp` is the focused security-contract test for the concrete `OpenSslSecurityProvider` and its integration with the public distributed EventBus security boundary.

Its purpose is to demonstrate that a configured peer credential cannot be substituted, replayed, redirected to another destination or topic, used outside its validity interval, or used after revocation; that protected frame bytes are confidential and integrity-protected; and that unauthenticated or unauthorized input never becomes trusted application data.

The primary invariant is:

**A frame is released as plaintext only after the provider has validated the protected envelope, authenticated the intended sender and destination, verified cryptographic integrity, enforced credential validity and revocation, enforced topic authorization, and accepted the embedded proof under the configured freshness and replay policy.**

The test must distinguish these independent security decisions:

1. Credential installation and configuration validation.
2. Outbound credential selection and proof validation.
3. Inbound proof parsing and peer authentication.
4. Topic authorization.
5. Protected-envelope parsing and resource-bound checks.
6. Authenticated decryption and endpoint/topic binding.
7. Embedded proof validation and single-use replay handling.
8. Key activation, overlap, retirement, and revocation.
9. Integration with `Distributed::Node` and the transport boundary.
10. Failure cleanup and non-disclosure of sensitive material.

A successful TCP write, a valid EventBus CRC, a syntactically valid frame, or a claimed peer name is not authentication. A successful HMAC check alone is not frame confidentiality. A successful AES-GCM decryption without the expected identity/topic binding is not authorization. The test must not collapse these properties into one generic “secure” result.

## 2. Ownership and dependency boundaries

### 2.1 Ownership

- `DistributedSecurityProviderTests.cpp` owns executable evidence for the concrete provider's public security behavior.
- `OpenSslSecurityProvider.hpp/.cpp` own the OpenSSL-backed implementation, credential/key state, proof format, authenticated encryption, and provider-local replay state.
- `DistributedEventSecurity.hpp` owns the provider-neutral polymorphic contract.
- `DistributedEventNode.hpp` owns the ordering of authentication, authorization, frame protection/unprotection, protocol decoding, and transport interaction.
- `DistributedEventProtocol.hpp/.cpp` own protocol framing and structural validation, not cryptographic trust.
- `DistributedEventTransport.hpp` and transport implementations own byte movement and transport lifecycle, not identity decisions.
- `PeerStateStore` owns durable event/sequence replay and deduplication state. It is distinct from the provider's process-local authentication-proof replay cache.
- Host/deployment code owns trusted identity provisioning, secret storage, key distribution, clock discipline, and operational response.

### 2.2 Dependency direction

The test must link only to the public `GPlatform::Events` target and use public headers. It must not compile or include OpenSSL implementation source directly, duplicate production cryptographic code, access private provider members, or depend on Level 2–11 systems.

OpenSSL headers may be included by production implementation code. The test should use the public provider API and should not create a second crypto implementation to validate the first.

### 2.3 Non-goals

This test does not replace:

- `DistributedEventTests.cpp`: distributed event envelope and node behavior beyond the focused security contract.
- `DistributedTcpTransportTests.cpp`: TCP framing, partial I/O, cancellation, and socket lifetime.
- `DistributedProcessIntegrationTests.cpp`: real process boundaries and deployment integration.
- `DistributedReliabilityTests.cpp`: durable delivery, ACK loss, outbox retries, and receiver deduplication.
- `EventBinaryFuzz.cpp`: sustained parser fuzzing.
- Deployment-level TLS/mTLS, certificate issuance, certificate revocation, operating-system secret storage, firewall policy, or key-management service integration.

The test may exercise the public Node path with deterministic in-memory transports, but it must not claim that this proves TLS, network metadata confidentiality, certificate lifecycle, or production secret provisioning.

## 3. Security model and trust assumptions

### 3.1 Adversary capabilities

Assume a remote party can:

- Claim any peer identity or destination.
- Submit empty, oversized, malformed, truncated, or trailing proof/envelope bytes.
- Replay a previously accepted proof or protected frame.
- Modify any byte in a proof, envelope header, ciphertext, or authentication tag.
- Substitute a different source identity, destination identity, or topic.
- Use an unknown, expired, not-yet-valid, retired, or revoked key identifier.
- Attempt unauthorized topics after presenting an otherwise valid credential.
- Trigger repeated failures to consume CPU, memory, replay-cache capacity, or map entries.
- Race authentication, authorization changes, key rotation, retirement, and revocation with send/receive operations.
- Supply attacker-controlled lengths and identifiers designed to cause overflow, excessive allocation, or unbounded state growth.

The provider must fail closed under these conditions. The test must use deterministic fixtures and must never use real production credentials.

### 3.2 Trust assumptions

- Peer identity to pairwise key mapping is provisioned through a trusted channel outside this provider.
- The local identity passed to the provider is stable, non-empty, and configured correctly by the host.
- Pairwise keys are generated with a cryptographically secure random source and are independently provisioned to the intended endpoints.
- Hosts maintain clocks within the configured authentication skew.
- Key material is protected at rest by the host's secret-management facility.
- Deployments needing transport-metadata confidentiality or network-level mutual certificate identity additionally use TLS 1.3 with mutual authentication where appropriate.

The provider must never treat an IP address, DNS name, socket success, peer-supplied string, topic string, CRC, or sequence number as a cryptographic credential.

## 4. Public contract under test

The test must cover the public behavior exposed by:

- `OpenSslSecurityProvider(localIdentity, authenticationClockSkew)`
- `GenerateKey(Key&)`
- `CreateAuthenticationProof(peer, keyId, key, issuedAt, proof)`
- `InstallPeerKey(peer, PeerKey, makeActive, error)`
- `RetirePeerKey(peer, keyId)`
- `RevokePeer(peer)`
- `SetPeerAuthorization(peer, allowedTopics)`
- `Authenticate(peer, proof)`
- `AuthenticateOutbound(destination, proof)`
- `Authorize(peer, topic)`
- `ProvidesEmbeddedAuthentication()`
- `ProtectFrame(peer, topic, proof, frame, protectedFrame, error)`
- `VerifyFrame(peer, topic, proof, frame, error)`
- `UnprotectFrame(peer, topic, proof, protectedFrame, frame, error)`

The test must follow the public semantic distinction between source and destination:

- On a sender, the configured peer/key is the **destination** for outbound protection.
- On a receiver, the configured peer/key is the **source** for inbound authentication and unprotection.
- The proof identity is the sender's local identity.
- The receiver's local identity must match the envelope's authenticated destination.
- A sender-side outbound proof check does not replace receiver-side inbound proof verification.

The base `SecurityProvider` compatibility defaults are not proof that a concrete provider implements cryptography. This test must instantiate the real `OpenSslSecurityProvider` for all cryptographic claims.

## 5. Required cryptographic and wire invariants

### 5.1 Key generation and key material

- `GenerateKey` must return a complete 256-bit key on success.
- Repeated successful generations must produce distinct keys with overwhelming probability; the test should compare a meaningful batch rather than rely on one pair as a cryptographic proof.
- A failed random-source operation must be reported as failure and must not leave a success-shaped usable key.
- All-zero keys must be rejected by credential installation.
- The test must never print, log, persist, or embed key bytes in diagnostics or repository fixtures.
- Credential input passed to installation must not remain as an unintended extra live copy after the call's documented ownership transfer/cleanup behavior.
- The test may verify observable lifecycle outcomes, but must not claim to inspect secure memory cleansing directly through private implementation details.

### 5.2 Proof format and authentication

The current proof contract is versioned and contains sender identity, key identifier, issue time, a fresh nonce, and an HMAC-SHA-256 authenticator. The proof is bounded and must be parsed without reading outside the supplied span.

Required behavior:

- Accept a well-formed proof whose identity, key, MAC, and timestamp match the configured peer credential.
- Reject a proof for a different claimed sender.
- Reject a proof authenticated with a different key.
- Reject a modified MAC, nonce, timestamp, identity, key ID, version, or length field.
- Reject empty, undersized, oversized, truncated, overlong, and trailing-byte proof encodings.
- Reject invalid key identifiers and invalid identity lengths.
- Reject proofs issued outside the configured clock-skew window, including sufficiently old and future-dated proofs.
- Accept only a proof whose credential is currently valid under its `notBefore`/`notAfter` interval.
- Reject proofs for unknown, retired, or revoked credentials.
- Reject a previously accepted proof on second use.
- A proof rejected because its protected frame fails authentication must not be consumed as a valid one-time proof.
- A valid proof must be bound to the expected peer identity, not merely to the key ID.

The test must use explicit timestamps around the validity boundaries and a small, controlled clock-skew configuration. Avoid tests that depend on arbitrary sleeps or a narrow race against `system_clock::now()`.

### 5.3 Authenticated frame protection

The concrete provider's protected representation uses authenticated encryption. For the current implementation contract, AES-256-GCM protects the frame and HMAC-SHA-256 authenticates the embedded proof.

The test must establish:

- Successful protection produces a bounded envelope distinct from plaintext for non-empty test payloads.
- A fresh cryptographic encryption nonce is used for each protection operation under the same key.
- Decryption returns exactly the original plaintext only after successful GCM tag verification.
- A one-bit modification to ciphertext, tag, nonce, envelope header, embedded proof, key identifier, or authenticated metadata is rejected.
- Truncated, empty, malformed, unsupported-version, oversized, and trailing-byte envelopes are rejected.
- Unknown key IDs and invalid key validity windows are rejected.
- The source identity, destination identity, topic, and security-relevant envelope header are authenticated as associated data.
- A frame protected for one destination cannot be opened by a provider configured with a different local identity.
- A frame protected for one topic cannot be opened under another topic.
- A frame from one source cannot be substituted as a different source.
- No plaintext is returned on any failure path. The output buffer must be empty or otherwise have the exact failure-state guarantee documented by the public API; the test must assert that contract explicitly.
- Output buffers and error strings from a previous successful call must not cause a later failed call to appear successful.

The test must not infer confidentiality merely because ciphertext differs from plaintext. Integrity, identity binding, destination binding, topic binding, and failure-output behavior must be asserted separately.

### 5.4 Proof embedded in the protected envelope

When `ProvidesEmbeddedAuthentication()` returns true:

- The provider must validate the embedded proof as part of `UnprotectFrame`.
- The proof must be checked only after the protected envelope's cryptographic integrity has succeeded, so unauthenticated ciphertext cannot consume a valid one-time proof.
- The embedded proof must be bound to the protected source, destination, and topic context.
- A valid proof cannot be replayed in a second protected delivery.
- An invalid proof must never produce plaintext.
- A corrupted envelope containing a valid proof must not consume that proof.
- The Node must not require a second, unrelated proof channel for this provider's embedded-authentication mode.
- A provider returning false from this capability must follow the separate-authentication path defined by the Node contract; do not silently treat the two modes as equivalent.

## 6. Credential configuration and lifecycle matrix

The test must verify credential state transitions through public methods.

| Scenario | Required result |
|---|---|
| Valid peer credential | Installation succeeds and the configured peer can authenticate |
| Empty peer identity | Rejected |
| Oversized peer identity | Rejected |
| Empty/invalid key ID | Rejected |
| Key ID outside the allowed character/length grammar | Rejected |
| All-zero key | Rejected |
| `notAfter <= notBefore` | Rejected |
| Empty topic allowlist | Rejected |
| Empty or oversized topic entry | Rejected |
| Duplicate key ID for the same peer | Rejected without replacing the existing key |
| Same key ID under a different peer | Behaves according to peer-scoped key namespace |
| Install inactive key | Key is available only according to the documented inbound/outbound activation rules |
| Activate replacement key | New outbound operations use the replacement key |
| Rotation overlap | Previously installed, still-valid inbound key remains usable during the documented overlap window |
| Retire active key | Rejected |
| Retire unknown key | Rejected |
| Retire non-active old key | Succeeds and old-key operations subsequently fail |
| Revoke known peer | Succeeds, clears active selection, and rejects subsequent authentication/protection |
| Revoke unknown peer | Returns the documented failure result |
| Install after revocation | Explicit re-provisioning follows a documented policy and does not silently revive stale credentials |
| Change topic authorization | New policy is enforced on subsequent operations |
| Authorization change to empty/invalid policy | Rejected without replacing the last valid policy |

Rotation tests must distinguish active outbound selection from inbound overlap acceptance. They must not assume that installing a replacement automatically invalidates all old in-flight credentials unless the contract explicitly says so.

The test must include the following lifecycle sequence:

1. Provision an initial key on both endpoints.
2. Authenticate and exchange a protected frame.
3. Install a replacement key on both endpoints.
4. Activate the replacement on the sender.
5. Confirm new frames use the replacement key.
6. Confirm the old key remains accepted only during the documented overlap.
7. Retire the old key after the overlap requirement is met.
8. Confirm old-key proof/frame attempts fail.
9. Revoke the peer.
10. Confirm all credentials for that peer fail closed.

## 7. Authorization invariants

Authentication does not imply permission to publish to every topic.

- A configured peer may access an explicitly allowed topic.
- The same authenticated peer must be denied for a topic not in its allowlist.
- Empty topics must be denied.
- Topic matching must be exact according to the documented canonical representation; the test must not assume case folding, trimming, wildcard expansion, or normalization unless explicitly specified.
- Authorization must be enforced by both `ProtectFrame` and `UnprotectFrame`.
- Changing the allowlist must take effect on subsequent calls according to the provider's documented synchronization/consistency contract.
- Revoked peers must not regain topic access through a stale authorization record.
- An unauthorized attempt must not consume a valid proof unless the API explicitly defines and documents that behavior; for the current embedded proof flow, authorization and proof-consumption order must be tested as a security invariant.

The test must include allowed-topic, denied-topic, empty-topic, altered-topic, and policy-update scenarios on both sender and receiver paths.

## 8. Replay, time, and bounded-state behavior

The provider's authentication-proof replay cache is process-local. It is not the same as durable event sequence replay state in `PeerStateStore`.

Required proof replay scenarios:

- First use of a valid proof succeeds.
- Second use of the identical proof fails.
- Two independently generated proofs for the same peer/key/time are distinct and both may succeed when otherwise valid.
- A proof with a changed nonce but invalid MAC fails.
- A proof with a reused nonce but otherwise recomputed valid MAC is rejected according to the uniqueness policy.
- Expired and future-dated proofs fail at deterministic clock boundaries.
- A proof rejected due to GCM tag failure is not recorded as successfully consumed.
- Cache capacity is bounded.
- When the cache reaches its documented capacity, new proofs fail closed rather than evicting still-live replay records and making them replayable.
- Expired replay records may be reclaimed only under the documented expiry policy.
- Cache behavior under concurrent authentication calls is race-free and single-use: concurrent attempts using the same proof cannot both succeed.

The test must not confuse:
- authentication proof replay protection;
- protected-frame integrity;
- distributed frame sequence validation;
- durable application event deduplication.

Each belongs to a different boundary and requires separate assertions.

## 9. Node integration contract

A focused integration scenario must prove that the public `Distributed::Node` path cannot bypass the real provider.

Use a deterministic in-memory `Transport` double that captures the exact bytes sent and returns controlled inbound bytes. The double must:

- implement only the public transport contract;
- capture immutable copies of sent frames;
- support deterministic inbound frame injection;
- expose close state for lifecycle assertions;
- be safe if the tested path accesses it from more than one thread;
- avoid real network dependencies and fixed filesystem artifacts.

The Node integration must demonstrate:

1. Sender Node rejects invalid destination, topic, or outbound proof before sending bytes.
2. Sender Node protects the protocol frame before transport handoff.
3. Receiver Node rejects tampered protected bytes.
4. Receiver Node accepts a valid protected frame from the configured source and topic.
5. Receiver Node does not expose plaintext when authentication, authorization, decryption, or protocol validation fails.
6. The embedded proof is verified by the receiver as part of unprotection.
7. Replaying the same protected frame/proof is rejected.
8. A frame protected for a different destination or topic is rejected.
9. Transport failure does not turn a failed protection/authentication result into success.
10. The Node does not decode or dispatch an application event before the security boundary succeeds.

The test should assert externally visible behavior and call ordering through controlled doubles where the public API permits it. It must not inspect private Node members or rely on implementation-specific call counts that are not part of the contract.

## 10. Negative testing, parser robustness, and fuzz-adjacent coverage

Every parser-facing public operation must be exercised with malformed input classes, not only one corrupted byte.

At minimum, cover:

- zero-length proof and envelope;
- every truncation boundary for fixed-size headers;
- invalid version and magic;
- invalid identity/key-ID lengths;
- lengths larger than the remaining input;
- integer-overflow-shaped lengths;
- unexpected trailing bytes;
- unknown key IDs;
- malformed UTF-8 or arbitrary non-text bytes where the format permits byte strings;
- corrupted MAC and GCM tag;
- invalid nonce length;
- empty ciphertext and boundary-sized payloads;
- maximum accepted payload and one byte above the configured limit;
- repeated malformed input to verify bounded failure behavior.

A compact deterministic table-driven corpus is preferred. The unit test must finish quickly and reproducibly; sustained mutation belongs in the dedicated fuzz target. No malformed input may crash, throw unexpectedly across a noexcept/public boundary, allocate without a configured bound, mutate credential state, consume a valid proof prematurely, or return partial plaintext.

## 11. Concurrency and lifecycle requirements

The provider is shared through a polymorphic interface and may receive concurrent send/receive activity. Its mutable credential, revocation, authorization, and replay state must therefore have a documented thread-safety contract.

Required concurrent scenarios:

- Many independent valid proofs authenticate concurrently without cross-peer state corruption.
- Two concurrent attempts using the same one-time proof yield at most one success.
- Revocation racing with authentication has a deterministic documented linearization point; after revocation completes, no later operation may succeed using the revoked peer.
- Authorization updates racing with frame protection/unprotection never produce data races or undefined behavior.
- Key rotation racing with outbound protection uses either the old or new complete credential state, never a partially installed key.
- Retirement racing with inbound verification follows a documented linearization point and never accesses erased key material.
- Destruction occurs only after worker/test threads have stopped; no test may intentionally race object destruction with an active member call unless the API explicitly supports it.

Use barriers, latches, promises/futures, and bounded waits. Do not use arbitrary sleeps as evidence that a race occurred. Run the focused test under the supported ThreadSanitizer profile where available.

## 12. Diagnostics and secret-handling requirements

Failures must be diagnosable without leaking secrets.

A failed scenario should identify:

- scenario name and security phase;
- source/destination peer identifiers using synthetic test names;
- topic name using a non-sensitive fixture;
- key identifier, but never key bytes;
- expected and observed decision;
- bounded public error text;
- whether the failure occurred during installation, proof creation, outbound authentication, authorization, protection, unprotection, replay detection, rotation, retirement, revocation, or Node integration.

The test and its doubles must never log or assert by printing:

- raw key material;
- full authentication proofs;
- plaintext production-like payloads;
- ciphertext or authentication tags as diagnostic dumps;
- secret-store contents;
- environment variables or host-specific credential paths.

Synthetic test payloads may be compared in memory. If an assertion needs to show a mismatch, report sizes, scenario identifiers, and non-secret metadata rather than dumping byte arrays.

## 13. Build and CTest contract

The owning file `tests/CMakeLists.txt` already includes `DistributedSecurityProviderTests` in the ordinary EventBus test inventory. The contract is:

- Target name: `DistributedSecurityProviderTests`.
- Source: `DistributedSecurityProviderTests.cpp`.
- Link: `GPlatform::Events`.
- Language: C++20.
- CTest name: `GPlatform.Events.DistributedSecurityProviderTests`.
- Build gate: `GPLATFORM_EVENTS_BUILD_TESTS`.
- Assertions remain active in all supported test configurations.
- Compiler warnings follow the existing EventBus test policy.
- Apply `gplatform_events_apply_sanitizer(DistributedSecurityProviderTests)`.
- Do not add OpenSSL discovery or linkage only for this test; the production EventBus target owns its OpenSSL 3.x dependency and exports the required link dependency.
- Do not add a second target or duplicate CTest registration.
- Do not introduce test-only dependencies into the production library.
- Do not make this test depend on execution order or artifacts from another test.

The test must remain selectable by its exact CTest identity and runnable independently.

## 14. Local verification workflow

Run these commands from the repository root on a supported toolchain. They configure, build, and execute local tests only; they do not invoke GitHub Actions or any CI workflow.

### Configure the EventBus test suite

```powershell
cmake -S . -B build -DGPLATFORM_BUILD_TESTS=ON -DGPLATFORM_EVENTS_BUILD_TESTS=ON
```

### Build the focused security target

```powershell
cmake --build build --config Debug --target DistributedSecurityProviderTests
```

### Run only this test

```powershell
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\.DistributedSecurityProviderTests$" --output-on-failure
```

### Run the distributed EventBus security/reliability group

```powershell
ctest --test-dir build -C Debug -R "^GPlatform\\.Events\\.(Distributed|EventSecurity)" --output-on-failure
```

### Sanitizer verification

Select a supported profile through the EventBus-owned `GPLATFORM_EVENTS_SANITIZER` option. ThreadSanitizer is particularly relevant to concurrent proof replay, key rotation, authorization updates, and revocation. Do not combine incompatible sanitizer runtimes. Sanitizer availability depends on the compiler and platform.

For multi-configuration generators, use the same configuration for build and CTest. The exact build directory and configuration may be adjusted for the local generator, but the target and CTest names must remain stable.

## 15. Acceptance criteria

The test is complete only when executable evidence demonstrates all applicable items below:

1. Valid random keys are generated and malformed/zero credentials are rejected.
2. Peer credentials are validated for identity, key ID, key bytes, validity interval, and topic policy.
3. Proofs authenticate only the intended peer and reject wrong-key, wrong-identity, malformed, stale, future, and modified variants.
4. Proof nonces are fresh and accepted proofs are single-use.
5. A failed protected-frame integrity check does not consume an embedded one-time proof.
6. AES-GCM protection returns the original plaintext only after tag verification.
7. Ciphertext, tag, nonce, envelope header, source, destination, and topic substitution are rejected.
8. Failure paths never expose partial or stale plaintext.
9. Unknown, expired, not-yet-valid, retired, and revoked keys fail closed.
10. Key rotation supports the documented overlap and activation semantics without silently accepting retired credentials.
11. Revocation disables authentication, authorization, and frame operations for the peer.
12. Topic allowlists are enforced independently from authentication on both outbound and inbound paths.
13. Replay-cache capacity is bounded and full-cache behavior fails closed according to policy.
14. Concurrent use of one proof yields at most one successful authentication.
15. Concurrent rotation, authorization update, and revocation are race-free and have documented outcomes.
16. The real provider is exercised through the public Node integration path.
17. Invalid security input never reaches protocol decoding or application delivery.
18. The test is deterministic, isolated, repeatable, and safe under parallel CTest execution.
19. Diagnostics contain no keys, proofs, tags, or sensitive payload dumps.
20. The target builds and runs through the existing CMake/CTest registration with assertions enabled.
21. No test result is described as proof of TLS, PKI, secure key provisioning, or production secret storage.
22. All failures return a non-zero test process status and identify the violated security invariant.

A test that only checks one successful round trip, one altered ciphertext, or a successful key rotation does not satisfy this contract. Each security property must have a positive case, a negative case, and boundary coverage where applicable.

## 16. Maintenance and change control

When changing the test or provider contract:

1. Keep this test focused on cryptographic provider behavior and its security boundary.
2. Keep the proof and envelope format expectations aligned with the provider implementation and its public documentation.
3. Update the scenario matrix whenever key lifecycle, proof freshness, replay policy, authorization, or envelope semantics change.
4. Do not weaken a security assertion to accommodate a production defect; fix the owning implementation or explicitly revise the contract through review.
5. Do not introduce hard-coded production secrets, deterministic production key material, or real network endpoints.
6. Keep test fixtures synthetic and scoped to each scenario.
7. Keep tests independent of execution order and safe under parallel execution.
8. Keep CMake target, CTest identity, and this document synchronized.
9. Preserve the distinction between provider proof replay and durable distributed-event replay.
10. Record any unsupported guarantee as an explicit limitation rather than implying that the test proves it.

## 17. Related source and contract documents

- `../README.md` — EventBus system architecture and public behavior.
- `../SECURITY.md` — deployment security, key provisioning, rotation, and TLS boundary.
- `../DISTRIBUTED_TRANSPORT.md` — distributed transport contract and operational boundary.
- `../CMakeLists.txt` — EventBus production target, OpenSSL dependency, test options, and sanitizer policy.
- `CMakeLists.txt` — test target inventory and CTest registration.
- `DistributedEventTests.cpp` / `DistributedEventTests.md` — distributed event and Node integration.
- `DistributedReliabilityTests.cpp` / `DistributedReliabilityTests.cpp.README.md` — durable delivery and event-level replay.
- `DistributedTcpTransportTests.cpp` — TCP framing and socket lifecycle.
- `DistributedProcessIntegrationTests.cpp` / `DistributedProcessIntegrationTests.cpp.README.md` — process-level integration.
- `../include/GPlatform/Events/Distributed/DistributedEventSecurity.hpp` and its `.md` contract — provider-neutral security interface.
- `../include/GPlatform/Events/Distributed/OpenSslSecurityProvider.hpp` and `OpenSslSecurityProvider.README.md` — concrete provider API and behavior.
- `../include/GPlatform/Events/Distributed/DistributedEventNode.hpp` and its `.md` contract — security call ordering at the Node boundary.
- `../include/GPlatform/Events/Distributed/DistributedEventProtocol.hpp` and its `.md` contract — structural frame validation.
- `../include/GPlatform/Events/Distributed/PeerStateStore.hpp` and its `.md` contract — durable event/sequence replay state.

This document is the target-state specification for `DistributedSecurityProviderTests.cpp`. It defines the required evidence, not a claim that every requirement is currently implemented or verified.
