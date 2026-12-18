# Android Window and Surface Adapter

Receives the Android native window/surface and reports create, resize, and destroy transitions to the rendering composition boundary. Level 6 owns host lifecycle notifications; Level 5 owns Vulkan swapchain/EGL surface resources. Native window handles must not outlive their Android ownership callbacks.
