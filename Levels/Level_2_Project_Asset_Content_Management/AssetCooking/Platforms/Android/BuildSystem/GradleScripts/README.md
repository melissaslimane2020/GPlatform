# Gradle Script Templates

Owns version-pinned Gradle settings for generated Android game projects.

The template must:
- use the Gradle Wrapper;
- pin Android Gradle Plugin and plugin repositories;
- declare compile/target/min SDK values explicitly;
- pin the NDK version used by `externalNativeBuild`;
- define supported ABI filters and build variants;
- keep signing configuration external (environment/local properties/secret store);
- expose deterministic output locations and build diagnostics.

Do not add an unpinned `latest` dependency. Update tool versions only as a reviewed compatibility set and validate the set with a clean sample-project build.
