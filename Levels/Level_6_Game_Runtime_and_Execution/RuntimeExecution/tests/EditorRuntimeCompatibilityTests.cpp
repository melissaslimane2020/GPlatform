#include "GPlatform/Core/EngineRuntime.hpp"

#include <cassert>
#include <filesystem>
#include <string>

int main() {
    const auto testDirectory = std::filesystem::temp_directory_path() /
        "gplatform-editor-runtime-compatibility-test";
    const auto configPath = testDirectory / "Editor.cfg";
    std::error_code ignored;
    std::filesystem::remove_all(testDirectory, ignored);

    GPlatform::Core::EngineRuntime runtime;
    assert(runtime.Initialize(configPath));
    assert(runtime.IsInitialized());
    assert(runtime.Jobs().IsRunning());
    assert(runtime.Config().GetBool("renderer.vsync", false));
    assert(!runtime.Config().GetBool("editor.auto_save", true));
    assert(runtime.Config().GetInt("editor.auto_save_interval_seconds", 0) == 120);

    void* frameAllocation = runtime.FrameMemory().allocate(64);
    assert(frameAllocation != nullptr);
    assert(runtime.FrameMemory().used() >= 64);
    runtime.BeginFrame();
    assert(runtime.FrameMemory().used() == 0);

    runtime.Shutdown();
    assert(!runtime.IsInitialized());
    assert(!runtime.Jobs().IsRunning());

    std::filesystem::remove_all(testDirectory, ignored);
    return 0;
}
