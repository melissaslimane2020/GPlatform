# Gradle Project Generator

Renders the reviewed Android project template using validated export settings.

Inputs include application identity, SDK/NDK versions, ABIs, renderer selection, runtime artifact map, asset manifest, build variants, and signing mode. The generator must validate all required fields, escape values safely, reject path traversal, and produce deterministic files.

Generated projects must not contain absolute paths from the exporting workstation or secrets. A clean checkout of the generated project must be buildable using its Gradle Wrapper after the documented SDK packages are installed.
