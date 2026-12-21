# Legacy configuration test archive

The files under `Archive/` are retained as historical regression evidence for the removed `GPlatform::Core` configuration facade. They are not built as active tests because that facade is no longer the public Level 1 Configuration contract. Do not restore their former root-level targets or add compatibility headers solely to make the archived sources compile.

Active ownership and replacement coverage:

| Archived test | Active owner tests |
|---|---|
| `LegacyAtomicConfigurationPersistenceTests.cpp` | `Security/ConfigurationBackupRepositoryTests.cpp`, `Unit/ConfigurationServiceTests.cpp` |
| `LegacyConfigurationLayerStackTests.cpp` | `Unit/ConfigurationServiceTests.cpp`, `Unit/ConfigurationSchemaContractTests.cpp` |
| `LegacyConfigurationProfilesTests.cpp` | `Unit/ConfigurationSchemaContractTests.cpp`, `Unit/ConfigurationServiceTests.cpp` |
| `LegacyConfigurationSecurityTests.cpp` | `Security/ConfigurationSecretStorageTests.cpp`, `Security/ConfigurationPlatformPathTests.cpp`, `Security/ConfigurationAuthenticatorTests.cpp` |
| `LegacyConfigurationTestingFrameworkTests.cpp` | `Compatibility/ConfigurationFormatMigrationTests.cpp`, `Security/ConfigurationBackupRepositoryTests.cpp`, `Unit/ConfigurationServiceTests.cpp` |
| `LegacyConfigurationValidationTests.cpp` | `Unit/ConfigurationSchemaContractTests.cpp`, `Unit/ConfigurationServiceTests.cpp` |

New behavior must be tested against `GPlatform::Configuration` and linked to the `GPlatform::Configuration` target. The archived tests are not a second implementation or a compatibility API.
