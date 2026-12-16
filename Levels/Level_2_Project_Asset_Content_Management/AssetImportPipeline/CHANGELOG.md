# Changelog

## 2026-12-16

- Established `AssetImportPipeline/` as the sole authoritative module directory.
- Relocated the existing AssetPipeline public header and implementation from ProjectManagement without changing the API or namespace.
- Updated runtime build registration and corrected the Asset Registry source/include paths after its prior centralization.
- Documented OBJ, MTL, Assimp, native mesh, image decoding, and ownership boundaries.
