# Distributed TCP transport topology

## Supported capability boundary

`Distributed::TcpTransport` is a **TCP client transport only**. It resolves
`TcpTransportConfig::host`, connects to `port`, and sends/receives length-
prefixed frames on that outbound connection. It does not bind a local address,
listen, accept connections, or manage inbound sessions. A successful TCP
connection is not evidence that a remote peer is authenticated.

This is an intentional deployment boundary, not an implicit server mode.
Do not use `TcpTransport` as a listener and do not describe a process using
only this class as a TCP server.

## Required inbound topology

When GPlatform must receive distributed events, deploy a separately owned
TCP ingress service (in-process or as a separate process) that owns the
listening socket and accepted connection lifecycle:

```text
Remote sender
    |
    | TCP connection
    v
External TCP ingress service
    |  bind/listen/accept
    |  connection quota + handshake/frame deadlines
    |  one bounded session object per accepted socket
    v
Per-connection Transport adapter
    |
    v
Distributed::Node::Receive(peer, topic, proof, ...)
    |
    | SecurityProvider authentication + topic authorization
    | authenticated frame decryption + protocol/integrity checks
    | sequence/replay validation
    v
Application event handling
```

The ingress service must adapt each accepted socket to an independent
`Distributed::Transport` implementation. The adapter must preserve the
transport framing contract expected by `TcpTransport`: a four-byte
big-endian frame length followed by exactly that many bytes. It must not
combine bytes from different sockets or allow one session's receive state to
leak into another session.

A session adapter is passed to a `Distributed::Node` instance and its
`Receive` method is called with the peer identity, topic, and proof supplied
by trusted application configuration. The peer identity and topic must not be
trusted merely because the remote client claims them. The configured
`SecurityProvider` must validate the proof and authorize the topic, and
`Node::Receive` must complete successfully before the application treats
the frame as an accepted event. For the production OpenSSL provider, the
proof is embedded in the protected frame and checked during authenticated
decryption. Generate a fresh single-use proof for each send attempt as
described in [SECURITY.md](SECURITY.md).

Do not write a second, weaker authentication protocol around TCP. Do not
dispatch raw or merely length-valid frames to application handlers. A
connection that fails authentication, authorization, decryption, integrity,
or replay validation must be rejected and closed according to the ingress
service's security policy.

## Minimum production requirements for the ingress service

The separately deployed listener is responsible for all server-side controls
that `TcpTransport` does not provide:

- **Bound endpoint:** explicit bind address and port, with an opt-in policy
  for wildcard/public interfaces.
- **Connection admission:** configurable maximum active sessions and a
  bounded listen backlog. Reject excess connections before allocating
  unbounded per-session state.
- **Per-session isolation:** one socket, framing state, receive/send
  serialization, cancellation state, and lifetime per accepted connection.
- **Authentication:** authenticate every session before accepting its first
  application event; revalidate each protected frame through the configured
  `SecurityProvider`. Close on failed authentication or authorization.
- **Deadlines:** bounded accept/handshake, frame-header, frame-body, idle, and
  shutdown deadlines. A peer must not hold a session or partial frame open
  indefinitely.
- **Frame bounds:** reject zero-length and oversized frames before allocation;
  use the same configured maximum frame size on both ends.
- **Graceful shutdown:** stop accepting first, optionally stop new work on
  existing sessions, allow a bounded drain period, then shutdown and close
  remaining sockets. Shutdown must wake blocked I/O and join owned workers.
- **Resource accounting:** expose active/rejected sessions, authentication
  failures, timeouts, malformed frames, and forced shutdowns without logging
  proofs, keys, plaintext payloads, or other secrets.
- **Failure isolation:** a malformed or slow client must not block the accept
  loop or unrelated sessions.
- **Transport security boundary:** use TLS 1.3 with mutual TLS when network
  metadata confidentiality or certificate-based endpoint identity is
  required. The EventBus frame security provider does not encrypt TCP
  metadata or replace mTLS; see [SECURITY.md](SECURITY.md).

The ingress service must also define how it maps an authenticated peer to
allowed topics and how it hands successful events into the local EventBus.
That mapping is application/deployment policy and must not be inferred from
an unauthenticated socket address.

## Operational consequence

A deployment that needs inbound distributed events is incomplete if it
contains only `TcpTransport`. It must provision, secure, monitor, and
operate the separate ingress service described above. If no such service is
deployed, the GPlatform process can initiate outbound TCP transport
connections but cannot accept inbound TCP sessions itself.

## Scope of this document

This document records the current supported architecture. It does not claim
that a `TcpServerTransport`, `TcpListener`, inbound session manager, or
server implementation exists in the EventBus library. Those are separate
future implementation work and must not be represented as available APIs.
