# GPlatform Android Emulator Orchestration (Level 2)

## Ownership and boundaries

\`gplatform_android_emulator.py\` owns Emulator binary discovery, installed system-image inventory, profile resolution, explicit AVD provisioning, Emulator process lifecycle, boot readiness, guest API/ABI verification and session ownership records. It delegates device transport to \`gplatform_android_adb.py\`; it does not start, kill, or reconfigure the global ADB server. Level 5 remains responsible for Vulkan/GLES capability and rendering correctness, Level 6 for Activity/native Runtime readiness and gameplay, and Level 7 for audio behavior.

The catalog at \`profiles/android-emulator-profiles.v1.json\` describes test intent. It is not an assertion that an SDK image or AVD exists. The current profiles target API 29 and API 36 \`google_apis\` x86_64 images, plus a software-rendered headless API 36 profile. Image availability depends on the installed SDK repository and must be checked on each host.

## Commands

Run from the Android Exporter Python directory, or use the installed CLI location:

\`\`\`sh
python gplatform_android_emulator.py inventory
python gplatform_android_emulator.py provision --profile phone-current-api36-x86_64
python gplatform_android_emulator.py start --profile phone-current-api36-x86_64 --session-file .gplatform/emulator-session.json --timeout 300
python gplatform_android_emulator.py deploy --session-file .gplatform/emulator-session.json --apk path/to/game-debug.apk --sha256 <apk-sha256> --build-report path/to/build-report.json --package com.example.game --activity .GameActivity --variant debug --report .gplatform/deploy-report.json
python gplatform_android_emulator.py stop --session-file .gplatform/emulator-session.json
\`\`\`

\`inventory\` reports the SDK-selected Emulator version, installed system images, listed AVDs, profile prerequisites and host acceleration diagnostics. \`provision\` creates an AVD only when the exact system image is already installed; it never downloads packages or overwrites an existing AVD. Use SDK Manager to install the exact system-image package explicitly before provisioning.

\`start\` uses the selected profile's GPU policy, disables snapshot load/save for a clean test session, and chooses an available even Emulator console port (or validates an explicitly requested port). It waits for the exact ADB serial derived from that port, \`sys.boot_completed=1\`, the required API level and primary guest ABI. It does not select the first connected ADB device. \`--headless\` adds \`-no-window\`; a headless profile is also honored by default.

\`start\` writes an ownership record only after guest readiness succeeds. If boot fails or the operation is cancelled, the process group started by that invocation is terminated. Emulator stdout/stderr are captured beside the session record as \`.emulator.log\`. \`stop\` validates the saved schema and checks the live process command line against the exact executable, AVD name and port before signaling the process. It never calls \`adb kill-server\`, never stops a different serial, and never deletes AVD userdata. Keep session records private and do not commit them.

## Deployment and readiness boundary

After \`start\` reports \`guest-ready-deployment-not-run\`, use the existing \`gplatform_android_adb.py deploy\` command with the verified APK, build report, package, Activity and exact serial from the session record. ADB deployment validates the artifact hash, build/export identity, package, variant, ABI/API compatibility and signer before installation. Its existing process observation is explicitly **not** Runtime readiness.

The session currently records artifact installation, Activity launch, Runtime readiness and test-suite execution as \`NOT_RUN\`. This is intentional: the current Level 6 host does not yet expose a production Runtime-ready/first-frame event contract that the Emulator runner can consume. A running PID or resumed Activity must never be promoted to \`RuntimeReady\` or \`PASS\`. Likewise, the selected GPU flag is recorded separately from the actual renderer/backend; the Emulator CLI selection alone is not proof of the effective graphics backend.

## Isolation, safety and reproducibility

- SDK, Emulator binaries, system images, AVD userdata and session records stay outside Git.
- No SDK package installation or system-wide setting changes occur in the orchestrator.
- AVD names and profile IDs are validated; subprocesses use argument arrays and \`shell=False\`.
- AVD provisioning is explicit and non-destructive. Existing AVDs are validated rather than replaced.
- The process is started on a reserved console/ADB port pair. A port race still fails closed at Emulator startup rather than attaching to another device.
- Session stop is restricted to a process whose command line matches the recorded owned process. A stale or mismatched PID is never signaled.
- Snapshots are disabled for the test launch. AVD userdata is retained; disposable AVD lifecycle remains an explicit higher-level policy.
- \`-accel-check\` output is captured as host diagnostics. Acceleration unavailability is reported, not silently changed or represented as graphics acceleration success.
- Logcat collection, APK deployment, runtime readiness, visual assertions, lifecycle/input/audio suites and performance sampling remain separate stages with separate evidence.

## Result semantics and acceptance limits

\`guest-ready-deployment-not-run\` proves only that the Emulator process remained alive, ADB exposed the explicitly selected serial, the guest completed boot, and the expected API/ABI matched. It does not prove package installation, app launch, native library loading, game scene loading, first rendered frame, audio, input, Vulkan support, device performance or release readiness.

Host-side tests cover catalog validation, installed image metadata parsing, fail-closed missing-image handling, boot/API/ABI readiness, port validation and refusal to stop an unowned process. They do not replace an SDK-backed AVD boot or a physical-device test. Emulator graphics and timing results are regression evidence only for the recorded host/Emulator/image/backend tuple, not representative phone GPU or thermal performance.
