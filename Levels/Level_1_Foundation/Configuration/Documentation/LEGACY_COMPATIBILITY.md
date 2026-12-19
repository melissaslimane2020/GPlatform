# Configuration Legacy Compatibility Contract

## Supported compatibility surface

The modern Configuration module supports reading the following historical data representations through the current `FileConfigurationStore` parser and `ConfigurationDeserializer`:

- GPCS1 and GPCS2 snapshot envelopes.
- GPCS3 snapshots without the modern SHA-256 integrity trailer; successful Load marks these for rewrite into the current GPCS3 integrity-framed representation.
- The historical `GPLATFORM_ATOMIC_V1` envelope, whose legacy checksum is used only to validate that historical envelope.
- The documented legacy typed and key=value configuration imports where the current deserializer/import API explicitly accepts them.

Compatibility is a data-reading promise. It does not mean the historical C++ implementation classes are part of the modern runtime.

## Archived implementation and test sources

The following source trees are historical reference material only and are not compiled by the modern CMake target:

- `src/Legacy/Archive/LegacyConfiguration.cpp`
- `src/Legacy/Archive/LegacyAtomicConfigurationStore.cpp`
- `src/Legacy/Archive/LegacyConfigurationProfiles.cpp`
- `src/Legacy/Archive/LegacyConfigurationSecurity.cpp`
- `Tests/Legacy/Archive/*`

They use older `GPlatform/Core` contracts and must not be included by modern product code. Their existence does not establish modern feature coverage. The active test classification is maintained in `Tests/TEST_MATRIX.md`.

## Reintroduction rule

A legacy implementation may return to an active target only after its required behavior has been ported to the current `GPlatform/Configuration` public API, its duplicate responsibilities have been removed, Windows and Android builds have been validated, and its source/test classification has been updated in the same change. Historical source files must not be added to the modern target as a shortcut.
