include(GNUInstallDirs)
find_package(Threads REQUIRED)

add_library(GPlatformJobSystem STATIC
    Source/JobSystem.cpp
    Source/JobGroup.cpp
    Source/JobSynchronization.cpp
    Source/RuntimeTaskCoordinator.cpp
)
add_library(GPlatform::JobSystem ALIAS GPlatformJobSystem)
set_target_properties(GPlatformJobSystem PROPERTIES EXPORT_NAME JobSystem)

add_library(GPlatformLevel1JobSystem INTERFACE)
add_library(GPlatform::Level1::JobSystem ALIAS GPlatformLevel1JobSystem)

target_include_directories(GPlatformJobSystem PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/Public>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_definitions(GPlatformJobSystem PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_features(GPlatformJobSystem PUBLIC cxx_std_20)
target_link_libraries(GPlatformJobSystem PUBLIC Threads::Threads)
target_link_libraries(GPlatformLevel1JobSystem INTERFACE GPlatformJobSystem)

if(MSVC)
    target_compile_options(GPlatformJobSystem PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformJobSystem PRIVATE /WX)
    endif()
else()
    message(FATAL_ERROR "The current Windows toolchain is unsupported. Use MSVC from Visual Studio 2022.")
endif()

if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
    target_compile_options(GPlatformJobSystem PRIVATE /fsanitize=address)
endif()

install(TARGETS GPlatformJobSystem
    EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Public/GPlatform/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/GPlatform"
)
