# Android Exporter

Coordinates Android game export using the existing Level 2 AssetCooking pipeline.

The exporter is an orchestration layer, not an independent asset database or runtime. It consumes a validated project snapshot, resolves the dependency graph, cooks/stages assets, selects compatible runtime artifacts, generates the Android project, invokes the build system, and returns a structured report.

A successful export means a verified APK/AAB was produced. A generated Gradle directory alone is not a successful game export.
