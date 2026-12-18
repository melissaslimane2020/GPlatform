add_library(GPlatformMeshSerialization STATIC
    src/MeshSerializer.cpp
)
add_library(GPlatform::MeshSerialization ALIAS GPlatformMeshSerialization)
set_target_properties(GPlatformMeshSerialization PROPERTIES EXPORT_NAME MeshSerialization)
target_include_directories(GPlatformMeshSerialization PUBLIC
    $<BUILD_INTERFACE:\${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(GPlatformMeshSerialization PUBLIC cxx_std_20)
target_compile_definitions(GPlatformMeshSerialization PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformMeshSerialization PUBLIC GPlatform::PrimitiveFactory)
if(MSVC)
    target_compile_options(GPlatformMeshSerialization PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()
install(TARGETS GPlatformMeshSerialization EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION \${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION \${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY "\${CMAKE_CURRENT_SOURCE_DIR}/include/"
    DESTINATION "\${CMAKE_INSTALL_INCLUDEDIR}"
)
if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformMeshSerializationTests tests/MeshSerializationSystemTests.cpp)
    target_link_libraries(GPlatformMeshSerializationTests PRIVATE GPlatform::MeshSerialization)
    if(MSVC)
        target_compile_options(GPlatformMeshSerializationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    endif()
    add_test(NAME GPlatform.MeshSerialization COMMAND GPlatformMeshSerializationTests)
    set_tests_properties(GPlatform.MeshSerialization PROPERTIES LABELS "level4;geometry;serialization;unit;corruption;compatibility" TIMEOUT 60)
endif()
