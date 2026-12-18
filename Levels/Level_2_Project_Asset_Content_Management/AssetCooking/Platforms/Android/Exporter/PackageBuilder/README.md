# Android Export Build and Artifact Verification

The generator creates a standalone Gradle project. Build it with the repository-pinned Wrapper and verify the resulting APK/AAB with:

```bash
python gplatform_android_build.py --project-dir <generated-project> --variant debug --artifact apk
python gplatform_android_build.py --project-dir <generated-project> --variant release --artifact apk
python gplatform_android_build.py --project-dir <generated-project> --variant release --artifact aab
```

The command resolves the locked CLI toolchain, invokes only `gradlew`/`gradlew.bat`, saves complete Gradle logs under `build-report/`, and emits a JSON report only after artifact checks succeed. It validates archive integrity, the runtime manifest, native ABI payloads, GameActivity host library, APK signature, APK zip alignment and ELF load-segment alignment. It explicitly does not claim device installation or a rendered gameplay frame.

Release signing secrets are read only from the documented `GPLATFORM_ANDROID_*` environment variables. Never store keystores, passwords, `local.properties`, or IDE machine state in source control.
