# LOD runtime selection

GPlatformLODSelector is the backend-neutral Level 5 runtime policy for selecting a mesh representation per visible instance.

## Selection contract

- LOD arrays are ordered finest-to-coarsest. Each level carries its mesh asset GUID, conservative world-space geometric deviation, and triangle count.
- Projected error is computed from geometric error, camera distance, vertical field of view, and viewport pixel height. Distance is clamped to the camera near plane.
- The selector chooses the coarsest representation that satisfies the target pixel error. If none satisfies it, the finest representation is retained.
- A previous frame's LOD index can be supplied to apply temporal hysteresis and suppress threshold chatter.
- A global triangle ceiling is enforced by repeatedly downgrading the instance with the lowest incremental projected-error cost per triangle saved.
- Invalid camera settings, duplicate instance IDs, malformed level ordering, and non-finite values reject the complete selection pass. If the coarsest available representations still exceed the budget, budgetExceeded is set explicitly.

## Integration boundary

The selector owns policy only. The caller supplies the per-instance LOD chain and camera metrics, applies each returned meshAssetGuid to its render item, and persists levelIndex as the next frame's previousLevel. It does not create GPU resources or mutate scene snapshots.

## Build and tests

The GPlatformLODSelector target is added to the desktop renderer graph. Its deterministic CPU tests are registered as GPlatform.LODSelector when GPLATFORM_BUILD_TESTS=ON.
