# Android Lifecycle Adapter

Maps Android start/resume/pause/stop and surface transitions into the runtime lifecycle contract. The initial platform-neutral state model is in `include/GPlatform/Runtime/Android/AndroidLifecycleState.hpp`. The adapter must serialize transitions, make shutdown idempotent, avoid rendering without a foreground surface, and coordinate safe simulation pause/resume.
