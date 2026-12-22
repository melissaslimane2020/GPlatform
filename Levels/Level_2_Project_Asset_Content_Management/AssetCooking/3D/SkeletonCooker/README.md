# SkeletonCooker

SkeletonCooker is the Level 2 owner of the renderer-neutral cooked skeleton artifact. It consumes a selected mesh from AssetImport::CIRDocument and emits the versioned JSON format GPlatform.SkeletonArtifact. It does not own source import, animation playback, GPU skinning, or renderer resources.

## Schema version 1

- schemaVersion: explicit compatibility version, currently 1.
- meshName: source mesh identity.
- joints: one record per CIR bone in stable source bone order. Each record stores a unique name, parentIndex (-1 for a root), and all 16 inverse-bind matrix components.
- vertexInfluences: one record per source vertex, preserving four joint indices and four weights.

A bone must resolve to exactly one node in the CIR scene hierarchy. The cooked parent is the nearest ancestor node that is also a bone of the selected mesh. Intermediate non-bone scene nodes are skipped. Ambiguous or missing bone nodes fail cooking instead of silently creating an incorrect rig.

Formal JSON shape is published in `schema/gplatform-skeleton-artifact.v1.schema.json` and installed with the module. The schema fixes the format identifier and version and defines joint, matrix and four-slot influence shapes; cross-record constraints such as valid parent/influence references and normalized weight sums are enforced by the C++ validator.

## Validation

The cooker rejects invalid mesh indices, meshes without bones, malformed/cyclic CIR node hierarchies, duplicate or empty bone names, missing/ambiguous bone nodes, unsupported artifact versions, invalid/self/cyclic joint parent links, and non-finite inverse-bind matrix components.

Every weight must be finite and non-negative. A positive weight must reference an existing joint. Non-zero four-weight sets must sum to one within 1e-3; all-zero sets are permitted for unskinned vertices. Joint indices in zero-weight slots are ignored because they do not contribute to deformation.

Serialize and Deserialize validate the complete artifact on both sides of the JSON boundary and report malformed JSON or incompatible format/version values through the error output.

## Build and tests

The SkeletonCooker object library is folded into GPlatformRuntime by AssetCooking/CMakeLists.txt. The public interface remains under this module's include directory. GPlatformSkeletonCookerTests is registered in AssetCooking/tests and is gated by GPLATFORM_BUILD_TESTS. Tests cover hierarchy derivation, inverse-bind preservation, weights, round-trip serialization, invalid indices, non-finite matrices, invalid hierarchy, unsupported versions and malformed input.
