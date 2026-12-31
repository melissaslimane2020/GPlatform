#include "GPlatform/Core/EngineRuntime.hpp"

#include <cassert>
#include <filesystem>
#include <string>

int main() {
    const auto configPath = std::filesystem::temp_directory_path() /
        "gplatform-editor-runtime-compatibility-test.cfg";
    std::error_code ignored;
    std::filesystem::remove(configPath, ignored);
    auto backupPath = configPath;
    backupPath += ".bak";
    std::filesystem::remove(backupPath, ignored);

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

    std::filesystem::remove(configPath, ignored);
    std::filesystem::remove(backupPath, ignored);
    return 0;
}
