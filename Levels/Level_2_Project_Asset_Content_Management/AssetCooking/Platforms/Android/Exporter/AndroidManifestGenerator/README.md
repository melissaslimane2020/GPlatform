# Android Manifest Generator

Generates `AndroidManifest.xml` from validated game metadata and a capability/permission request.

Requirements:
- use a validated application ID, label, version, orientation, and SDK policy;
- request only permissions required by declared game features;
- declare required/optional hardware features accurately;
- keep exported component and intent-filter declarations explicit;
- account for foreground-service and media-projection rules only when those features are actually requested;
- validate the merged manifest after Gradle processing.

Never add broad permissions by default or claim a feature works merely because its permission is declared.
