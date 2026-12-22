# Audio Voice Concurrency Scope and Live Policy Changes

## Purpose and ownership

Voice concurrency is owned exclusively by Level 7 `VoiceManagement`. The policy is admission control for new voice instances; it is not a second voice lifecycle or resource-ownership system. The engine's state mutex serializes rule installation/removal, voice admission, membership inspection, and replacement commit. The real-time mixer callback does not evaluate these rules.

The rule identity is the pair `(scope, key)`. A key is interpreted only within its scope, so the same text may name an independent source, category, and group rule. Empty identity strings opt a voice out of that scope. Rule keys are exact, case-sensitive identifiers; callers should normalize identifiers before submitting them.

## Scope definitions

| Scope | Identity on AudioPlaybackOptions | Membership | Intended use |
|---|---|---|---|
| Source | `concurrencySource` | Voices carrying the same source key | Limit simultaneous instances of one logical sound/event source, regardless of category or group. |
| Category | `concurrencyCategory` | Voices carrying the same category key | Coordinate a class of sounds, such as weapon, UI, ambience, or dialogue. |
| Group | `concurrencyGroup` | Voices carrying the same group key | Coordinate a named playback set, such as a boss encounter, one emitter, or a music layer family. |

These are independent constraints, not a hierarchy. A voice may participate in zero, one, two, or all three scopes. Group volume/mute/stop controls are separate live controls and do not replace concurrency rules. Mixer buses are also separate and must not be treated as concurrency scopes.

## Counting and eligibility

A matching rule counts every live member in its scope, including Playing, Paused, Scheduled, and Virtualized voices. These states reserve an instance slot. Stopped, Finished, Failed, and Invalidated voices do not count. A released or completed voice therefore stops consuming its concurrency slot even if a caller still retains an invalidated handle.

Counting membership and selecting a replacement victim are deliberately different operations:

- A replacement victim must be currently Playing and marked stealable.
- Paused, Scheduled, and Virtualized voices count against the limit but are not automatically stopped or replaced. This protects paused content and future scheduled playback from surprise loss.
- A voice with `stealable == false` is never a victim.
- `ReplaceOldest` orders eligible victims by start engine frame, then stable voice identity.
- `ReplaceLowestPriority` uses the engine's deterministic priority/audibility victim ordering. The incoming voice must have strictly higher priority than the selected victim.
- A scheduled incoming request is rejected when a rule is already at capacity; it never evicts a currently audible voice before its future start frame.

## Multiple matching rules and conflict resolution

All matching Source, Category, and Group rules are enforced conjunctively. Every exceeded rule must independently permit admission. If replacement is required by more than one exceeded rule, all of those rules must identify the same eligible existing voice. If they identify different victims, or any exceeded rule has no eligible victim, the new request is rejected. The engine never stops multiple voices to satisfy one incoming request.

A replacement is committed only after the incoming voice has passed validation, resource admission, and native playback initialization. If creation fails, the existing voice remains intact. Rule rejections and successful replacements are reflected in `AudioConcurrencyStats`.

The global engine voice and memory budgets remain separate upper bounds. Passing a Source/Category/Group rule does not guarantee admission when the global voice or memory budget is exhausted.

## Policy changes while voices are active

Rule updates are prospective and atomic with respect to engine control operations:

- `SetConcurrencyRule` installs or replaces the complete rule for its `(scope, key)`. The new rule is visible to the next serialized admission decision.
- Existing voices are not stopped, paused, reclassified, or otherwise mutated merely because a rule is added, replaced, or tightened.
- Lowering `maxInstances` below current membership creates temporary over-capacity. Existing members continue; new requests are rejected or replaced according to the new rule until membership falls below the limit.
- Raising `maxInstances` permits additional admissions immediately, subject to all other matching rules and global budgets.
- Changing `RejectNew`, `ReplaceOldest`, or `ReplaceLowestPriority` changes only how subsequent requests are admitted. It does not retroactively select a victim.
- `RemoveConcurrencyRule` removes only the admission constraint. It does not stop existing voices or alter their source/category/group identities.
- Replacing a rule is a whole-rule update. Callers must submit the complete desired key, scope, limit, and policy; there is no partially applied field update.

Because the engine mutex serializes these operations, an admission decision observes either the rule state before an update or the complete state after it, never a mixture. Concurrent callers are ordered by successful mutex acquisition; the API does not promise caller wall-clock ordering between racing threads.

## Failure and safety behavior

Invalid scopes, policies, empty keys, and zero limits are rejected without changing the installed rule. A failed rule update leaves the previous rule intact. A rejected playback request does not mutate any current voice. Callers should inspect the returned handle and engine error/statistics rather than assuming that a submitted request was admitted.

Concurrency checks run on the control path under the engine state mutex. They must not be moved into the real-time callback, and no external callback, file I/O, blocking wait, or user code may execute while the policy is being evaluated.

## Verification

`Engine/tests/Audio/AudioStandaloneTests.cpp` verifies independent Source, Category, and Group rules, all three policies, and live rule changes while voices are active. The suite must be run through the Level 7 audio-only CMake profile documented in the Level 7 README. A documentation change or successful GitHub upload is not a substitute for executing that test suite.
