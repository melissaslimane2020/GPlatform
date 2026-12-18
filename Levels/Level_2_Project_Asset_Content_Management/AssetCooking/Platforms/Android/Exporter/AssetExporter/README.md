# Android Asset Exporter

Converts or stages project assets into Android runtime-ready content.

Initial contract:
- preserve stable asset IDs and source provenance;
- include the transitive dependency closure from Level 2 DependencyExtraction;
- reject unresolved or type-mismatched references;
- record source hashes, output hashes, cooker version, target profile, and diagnostics;
- select texture/mesh/audio/shader formats only when the target runtime advertises support;
- never silently substitute or discard unsupported content.

Texture compression, mesh optimization, shader compilation, and streaming/chunk generation require concrete cooker implementations and tests; this README does not claim they are implemented.
