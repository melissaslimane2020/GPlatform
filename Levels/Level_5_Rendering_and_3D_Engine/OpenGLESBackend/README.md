# OpenGL ES Rendering Backend (Level 5)

Fallback rendering backend for Android devices where the required Vulkan capability tier is unavailable.

It must implement the same renderer-facing contracts as other Level 5 backends, report its actual GLES version/extensions, validate shader variants, and handle EGL context/surface loss and recreation. It must not be selected merely because Vulkan initialization failed without recording the reason and verifying GLES capability.

The current Android implementation supplies a capability-checked GLES 3.0 fallback inside VulkanBackend/AndroidGraphicsBackend.cpp. It now exposes a runtime vertex/fragment compile-link API with bounded diagnostics and owned program cleanup. This directory still does not contain a standalone OpenGLESBackend target or a scene renderer; program binding, material/resource contracts, program cache, context-loss recovery and physical-device verification remain outstanding.
