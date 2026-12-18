add_library(GPlatformMeshOperations STATIC
    src/MeshOperations.cpp
)
add_library(GPlatform::MeshOperations ALIAS GPlatformMeshOperations)
set_target_properties(GPlatformMeshOperations PROPERTIES EXPORT_NAME MeshOperations)
target_include_directories(GPlatformMeshOperations PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(GPlatformMeshOperations PUBLIC cxx_std_20)
target_compile_definitions(GPlatformMeshOperations PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformMeshOperations PUBLIC GPlatform::PrimitiveFactory)
if(MSVC)
    target_compile_options(GPlatformMeshOperations PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(GPlatformMeshOperations PRIVATE -Wall -Wextra -Wpedantic)
endif()
install(TARGETS GPlatformMeshOperations EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)
if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformMeshOperationsTests tests/MeshOperationsTests.cpp)
    target_link_libraries(GPlatformMeshOperationsTests PRIVATE GPlatform::MeshOperations)
    if(MSVC)
        target_compile_options(GPlatformMeshOperationsTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(GPlatformMeshOperationsTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.MeshOperations COMMAND GPlatformMeshOperationsTests)
    set_tests_properties(GPlatform.MeshOperations PROPERTIES LABELS "level4;geometry;mesh-operations;unit;topology;integrity;nested" TIMEOUT 60)
endif()
