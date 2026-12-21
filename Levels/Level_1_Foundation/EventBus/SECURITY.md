# Distributed EventBus security

## Production security provider

The distributed EventBus includes `OpenSslSecurityProvider`, constructed with
the node's local identity and backed by OpenSSL's AES-256-GCM and HMAC-SHA-256
implementations. It provides authenticated frame
encryption, destination binding, peer-key validity windows, explicit key
rotation, peer revocation, topic authorization, and single-use time-bounded
authentication proofs.

This provider encrypts the event frame before it reaches the TCP transport.
TCP keepalive, TCP_NODELAY, checksums, and the EventBus frame CRC are not
cryptographic security controls. The transport still exposes connection
metadata and frame lengths. Deployments requiring confidentiality of transport
metadata, network-level peer authentication, or protection across intermediaries
must additionally terminate TLS 1.3 with mutual certificate authentication at
the network boundary. The provider is not a substitute for TLS where those
properties are required.

## Provisioning and key lifecycle

- Generate an independent random 256-bit pairwise key with
  `OpenSslSecurityProvider::GenerateKey`. On the sender, install that key under
  the destination peer ID for frame encryption. On the receiver, install the
  same key under the sender's peer ID for frame decryption and proof validation.
  Generate the proof using the sender's own identity as the identity argument
  to `CreateAuthenticationProof`; the proof API creates its own cryptographic
  nonce. Do not derive production keys from passwords or commit keys to source
  control.
- Give each key a unique, never-reused short key ID and explicit UTC
  `notBefore`/`notAfter` values. `Node::Send`'s peer argument is the
  destination identity; `Node::Receive`'s peer argument is the source identity.
  The active destination key encrypts outbound frames; older unexpired keys
  remain available for inbound decryption during rotation.
- Install the replacement pairwise key on both endpoints before switching
  the sender's active key. Retire old key material only after the maximum
  message/retry retention window has elapsed, using
  `RetirePeerKey(peer, oldKeyId)`. The active key cannot be retired; activate
  its replacement first.
- Call `RevokePeer` immediately when a credential is suspected compromised.
  Revocation cleanses in-memory key bytes and rejects authentication and frame
  decryption for that peer. Persist revocation and key material in the host's
  protected secret store; this provider deliberately does not invent a
  filesystem secret store or write private keys to the repository.
- Configure an explicit allowlist of topic names for every peer. Authorization
  is checked on both frame protection and unprotection.
- Generate a new authentication proof for every send attempt, including
  Outbox retries. The proof API generates a fresh 16-byte nonce internally.
  Proofs are rejected outside the configured clock-skew window and after first
  use. Keep hosts synchronized with a trusted time source.

## Wire format and failure behavior

Authentication proofs contain a version, sender identity, key ID, Unix timestamp, 128-bit
nonce, and HMAC-SHA-256. The MAC binds the proof to the peer identity. The
proof is carried inside the protected envelope, so the receiving Node verifies
the actual sender proof without requiring a separate, unauthenticated proof
channel. Proofs are rejected outside the configured clock-skew window and
after first use. The provider maintains a bounded process-local replay cache;
when the cache is full it rejects new proofs rather than evicting still-live
replay entries. Generate a new proof for every send attempt.

Protected frames use AES-256-GCM. The envelope carries a version, encryption
key ID, embedded authentication proof, 96-bit random nonce, ciphertext, and
128-bit authentication tag. The source identity, destination identity, topic, and complete envelope header
are authenticated as associated data. The receiver checks the embedded source
identity against the remote peer argument and the envelope destination against
its configured local identity, preventing cross-peer, cross-destination, and
cross-topic substitution. Decryption returns plaintext only
after GCM tag verification. Tampered, truncated, expired-key, revoked-key,
unknown-key, and unauthorized-destination frames fail closed.

The existing EventBus sequence/high-watermark state remains responsible for
application-level event replay and duplicate detection. GCM authenticates each
frame but does not replace durable sequence tracking.

## Operational requirements and limitations

- Protect the host's key provisioning channel and secret store with OS-level
  access controls, encryption at rest, backup, audit, and least privilege.
- Rotate keys on a defined schedule and immediately after suspected exposure.
- Monitor authentication failures, expired credentials, replay rejection,
  authorization denials, and key-rotation completion without logging keys,
  proofs, plaintext payloads, or authentication tags.
- Construct `OpenSslSecurityProvider` with the local node identity.
  `AuthenticateOutbound` verifies the sender proof's HMAC against the
  destination's pairwise key; the remote receiver independently verifies the
  same proof against the source identity. The host must create the proof using
  the correct local identity and pairwise secret.
- The proof replay cache is process-local and bounded. A multi-process or
  multi-host deployment that shares one peer identity must coordinate proof
  nonces externally or issue separate identities per process.
- The provider does not implement X.509 certificate issuance, CRL/OCSP, or
  certificate expiry. Those are TLS/PKI responsibilities. If certificate
  lifecycle and network peer identity are required, use mTLS 1.3 in addition
  to this provider.
- Keep `Config::requireAuthentication` enabled in production. Disabling it
  is only suitable for isolated tests or deliberately unsecured deployments.
- OpenSSL is a required build dependency for the EventBus security target.
  Use a currently supported OpenSSL 3.x release and keep it patched.
