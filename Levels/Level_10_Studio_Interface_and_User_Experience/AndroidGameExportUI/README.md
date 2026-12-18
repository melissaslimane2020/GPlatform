# Android Game Export UI (Level 10)

Owns the user-facing Android export workflow inside the GPlatform studio. It presents export settings, toolchain readiness, progress, diagnostics, and output locations.

The UI calls Level 2 export/build application contracts. It does not implement asset cooking, toolchain discovery, Gradle invocation, runtime lifecycle, renderer backends, or package signing.

Every control must map to a real operation or be visibly unavailable. Long-running builds must expose progress/cancellation where supported and preserve actionable diagnostics. Do not present a successful export until Level 2 returns a verified artifact report.

This directory defines the UI ownership boundary; no editor panel is claimed as implemented.
