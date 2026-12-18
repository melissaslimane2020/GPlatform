# Vulkan Rendering Backend (Level 5)

Owns the Vulkan implementation of the shared rendering backend contract for platforms that expose a compatible Vulkan device/driver.

Android-specific requirements:
- create and own Vulkan instance/device/queues through the Level 5 backend contract;
- query physical-device features/extensions and select a supported capability tier;
- create/recreate the presentation surface and swapchain in response to Android native-window lifecycle changes;
- synchronize GPU work and retire resources safely;
- handle surface loss, out-of-date/suboptimal swapchains, device loss, and memory pressure;
- validate shader/resource compatibility and report unsupported features.

The Android native window is supplied by the Level 6 host; Level 5 owns swapchain and GPU presentation. Do not depend on Level 6 private implementation details.

This module README establishes ownership only. No Android Vulkan backend is claimed as implemented or build-integrated yet.
