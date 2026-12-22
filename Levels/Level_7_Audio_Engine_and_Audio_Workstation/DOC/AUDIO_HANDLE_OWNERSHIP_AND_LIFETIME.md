# Audio Handle Ownership, Concurrency, and Engine Lifetime

## Scope

This contract applies to the Level 7 audio runtime, its C++ AudioEngine / AudioVoice API,
and the stable C ABI in Engine/include/GPlatform/Audio/AudioPlaybackC.h.

## Ownership model

| Object/resource | Owner | Lifetime and invalidation |
|---|---|---|
| AudioEngine wrapper | Its creating C++ scope/caller | Non-copyable and non-movable. The wrapper owns a shared AudioEngineState; destruction calls Shutdown before releasing that owner reference. |
| AudioEngineState | AudioEngine plus temporary shared pins acquired by voice state / in-flight work | Owns the native engine, device, pools, command admission gates, and lifecycle synchronization. Shutdown closes producers/callbacks, drains active users, stops recovery, then destroys native resources. |
| AudioVoice handle | Each value/copy owns a shared_ptr<AudioVoiceState> | Copies may be used concurrently. The handle does not own the engine; its state has a weak_ptr back to the owner. A handle may outlive the wrapper but becomes invalid after shutdown or owner expiration. |
| AudioVoiceState | Engine voice pool while pooled, plus all external handle copies | A pool slot cannot be reused while an external handle still owns its state. Every reservation receives a fresh runtime-wide generation token. |
| C ABI engine token | Caller owns the opaque token value; the runtime owns its token storage and registry entry | The registry pins a shared control block per call. Destroy removes admission before shutdown. Token addresses remain tombstoned until process teardown to prevent pointer-address ABA. |
| C ABI voice ID | Runtime-wide opaque 64-bit generation token | Never reused. Lookup is scoped to the engine's live-voice map; release, shutdown, or foreign-engine lookup cannot resolve an old token. |

## C++ concurrency contract

- Independent copies of one AudioVoice may call query, mutation, and Release concurrently. The owning engine-state mutex serializes native control-plane operations.
- Do not concurrently assign, move, or destroy the same AudioVoice object while another thread invokes a method on that object. Copy the handle by value before handing it to another thread.
- A Release is terminal for that generation. It invalidates the shared voice state; all copies observe the invalidated state and cannot recreate native resources.
- A stale voice copy pins its AudioVoiceState, preventing the pool from reusing that state object. Reuse is permitted only after the last external copy is gone, and reuse still receives a new generation token.
- AudioEngine member operations may race with Shutdown while the AudioEngine wrapper object itself remains alive. The lifecycle mutex serializes initialization/shutdown; the state mutex serializes engine and voice control-plane operations.
- The AudioEngine C++ object's destructor must not race a member-function invocation. Callers must stop/join threads that invoke methods on the wrapper before allowing the wrapper's C++ lifetime to end. This is the ordinary C++ object-lifetime boundary, not a lock that can safely be acquired through an already-destroyed this.
- The audio callback never acquires the control mutex. Callback admission and active-reader gates are closed and drained before native callback context is released.

## C ABI concurrent destruction

Each C ABI call first looks up the opaque token under a process-wide registry mutex and obtains a shared_ptr to the control block. It then serializes through that control block's mutex. The public token is never dereferenced as an engine object.

gp_audio_engine_destroy() removes the token from the registry first, closing admission to new calls. It then takes the control mutex, marks the state closed, clears the C ABI voice map, and shuts down the native engine. Calls that pinned the state before registry removal either complete before shutdown or acquire the mutex afterward and fail because the state is closed. Calls arriving after removal fail lookup. Repeated destroy is a no-op.

Opaque token storage is retained until process teardown. This deliberately trades one tiny token allocation per created engine for non-reused token addresses, so an old pointer cannot alias a later engine through allocator address reuse. The engine control block and all native audio resources are still released after destroy and after the last in-flight call drops its shared pin.

A caller must not race mutation of the variable that stores the C handle itself (for example, writing handle = nullptr while another thread reads that variable). Pass a stable copied token value to concurrent calls. No C ABI operation may access a voice ID without also supplying its owning engine token.

## Locking and shutdown order

1. C ABI registry mutex: only pins/removes the control block; never held while waiting on engine shutdown.
2. C ABI control mutex: serializes the C ABI voice map and calls into the C++ engine.
3. C++ engine lifecycle mutex: serializes recovery-monitor stop/start with initialize/shutdown.
4. C++ engine state mutex: serializes control-plane access to native engine and voice state.
5. Callback/producer gates: closed and drained before callback context, queues, devices, or native engine storage are released.

The C ABI registry lock is released before the control mutex is acquired during destroy. The recovery monitor is stopped before the engine state mutex is acquired. This avoids lock inversion with in-flight recovery work.

## Verification coverage

The audio tests cover concurrent operations on copies of one C++ voice racing Release; engine Shutdown racing voice command producers, queue consumers, callback registration/dispatch, and voice release while the wrapper remains alive; a voice handle surviving destruction of its AudioEngine wrapper and becoming safely invalid; C ABI operations from multiple threads racing gp_audio_engine_destroy(), plus post-destroy and repeated-destroy calls; and generation-token non-reuse, stale-ID rejection, and cross-engine ownership rejection.

The real-time callback contract remains unchanged: ownership and synchronization work described here occurs on control threads or through bounded callback admission gates, never by taking the engine control mutex from the audio callback.
