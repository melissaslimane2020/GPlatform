# OpenGL ES Rendering Backend (Level 5)

Fallback rendering backend for Android devices where the required Vulkan capability tier is unavailable.

It must implement the same renderer-facing contracts as other Level 5 backends, report its actual GLES version/extensions, validate shader variants, and handle EGL context/surface loss and recreation. It must not be selected merely because Vulkan initialization failed without recording the reason and verifying GLES capability.

This directory establishes the intended owner; a working backend and device verification are not yet present.
