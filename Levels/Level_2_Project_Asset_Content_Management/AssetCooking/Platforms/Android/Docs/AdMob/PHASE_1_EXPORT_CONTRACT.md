# AdMob Android Export Contract (Phase 1)

## Ownership and scope

Level 2 Android Exporter owns the persisted Android export contract and validates it before generating a project. Level 10 Studio will author this configuration in a later UI phase. Level 6 runtime integration and the Google Mobile Ads SDK bridge are deliberately out of scope for Phase 1.

This phase does not claim that ads can be loaded or displayed. A generated project containing this metadata is not an AdMob-enabled runtime.

## Configuration

The optional top-level `ads` object is omitted when a project does not use AdMob. Existing Android projects therefore remain valid and acquire no advertising dependency.

When present, the object pins:
- `provider: admob` and `sdkLine: next-gen`.
- A valid AdMob application ID.
- An explicit `testMode` switch and separate test and production ad-unit IDs for every placement.
- Mandatory UMP consent metadata. Runtime work must complete the consent flow and apply applicable privacy settings before initializing the Mobile Ads SDK.
- An explicit audience policy (`ageTreatment` and `maxAdContentRating`) plus test-only UMP debug controls (`testDeviceHashedIds`, `debugGeography`, and consent reset). Test controls are rejected from release exports; age-treatment values are publisher declarations, not automatic age detection.
- A stable list of enabled/disabled ad placements, each with a unique project-local ID and a supported format.

The stable Phase 1 format allowlist is Banner, Adaptive Banner, Interstitial, Rewarded, Rewarded Interstitial, Native, and App Open. PiP Beta and Squeezeback Beta are intentionally excluded until their public APIs, compatibility requirements, and runtime behavior are implemented and tested.

Rewarded formats require an explicit positive reward item and amount. Interstitial and App Open formats require an explicit trigger. Placement and trigger strings are metadata only at this stage; no runtime event is wired yet.

## Security and export rules

- Never store signing credentials, user identifiers, or consent outcomes in the export profile.
- Keep test and production unit IDs separate. In this phase, `testMode` records the intended selection only; selecting the effective ID and enforcing release policy are deferred to the runtime/export integration phase.
- The exporter rejects malformed IDs, duplicate placement IDs, unsupported formats, missing UMP requirements, and incomplete reward/trigger contracts.
- The schema is strict. Unknown properties are rejected.
- No AdMob Gradle dependency, Manifest metadata, or Android permission is added in Phase 1.

## Next phase

Phase 2 will implement the Android SDK dependency and generated Manifest/Java bridge, including initialization ordering and UMP integration. Later phases will connect lifecycle-safe loading/showing, callbacks, rewards, and the Studio editor.
