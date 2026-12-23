add_executable(GPlatformWindowsEditorHostEntryPointTests
    WindowsEditorHostEntryPointTests.cpp
)
target_link_libraries(GPlatformWindowsEditorHostEntryPointTests PRIVATE
    GPlatform::WindowsEditorHostEntryPoint
)
target_compile_definitions(GPlatformWindowsEditorHostEntryPointTests PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
)
if(MSVC)
    target_compile_options(GPlatformWindowsEditorHostEntryPointTests PRIVATE
        /W4 /permissive- /Zc:__cplusplus /utf-8
    )
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformWindowsEditorHostEntryPointTests PRIVATE /WX)
    endif()
    set_property(TARGET GPlatformWindowsEditorHostEntryPointTests PROPERTY
        MSVC_RUNTIME_LIBRARY "${GPLATFORM_MSVC_RUNTIME_LIBRARY}")
endif()

add_test(
    NAME GPlatform.WindowsEditorHost.EntryPoint
    COMMAND GPlatformWindowsEditorHostEntryPointTests
)
