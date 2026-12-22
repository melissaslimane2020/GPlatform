# LODCooker

LODCooker is the Level 2 owner of renderer-neutral mesh LOD generation. It consumes a validated `AssetImport::CIRDocument` mesh and emits one versioned `GPlatform.LODArtifact` containing the source level and requested lower-detail levels. It does not select runtime LODs, issue renderer draw calls, or own GPU buffers.

## Artifact contract

Schema version 1 records, per level:

- Stable level index, screen-coverage switch threshold, requested and actual triangle ratios.
- Source vertex/triangle counts, cooked vertices and triangle indices.
- Morph target channels and skinning joint/weight attributes.
- Axis-aligned bounds computed from the cooked positions.
- Maximum and RMS source-vertex displacement to the generated cluster representatives, plus the spatial cluster cell size used.

The displacement fields are measured vertex-clustering errors. They are not presented as a Hausdorff surface-distance guarantee. The schema is installed with the module at `share/GPlatform/LODCooking/schema`.

## Generation and safety

Level 0 is an exact copy of the source mesh. Lower levels use deterministic spatial vertex clustering. Spatial and normalized UV cells define deterministic clusters. Large UV-island discontinuities remain separated by UV-cell boundaries; UVs, normals and tangents are averaged within a cluster. Skinning influences are accumulated by joint, reduced to the four strongest contributions and re-normalized. Morph-target deltas are averaged per channel, preserving channel identity and vertex alignment. Degenerate and duplicate triangles are removed. The cooker rejects malformed indices, non-finite attributes, invalid morph channel lengths, invalid weights, invalid options, and any requested tier for which the source cannot produce a genuine reduction.

Screen-coverage thresholds must be strictly descending. Target triangle ratios must be strictly descending and within (0, 1). The actual ratio is recorded because topology and preserved attribute seams can prevent an exact target from being reached.

## Build and tests

The module is compiled into `GPlatformRuntime` by `AssetCooking/CMakeLists.txt`. Its public contract lives under the module-owned include directory. `GPlatformLODCookerTests` is registered in `AssetCooking/tests` and is gated by `GPLATFORM_BUILD_TESTS`.
