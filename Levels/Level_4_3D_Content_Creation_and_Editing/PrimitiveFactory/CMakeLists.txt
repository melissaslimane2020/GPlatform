add_library(GPlatformPrimitiveFactory STATIC
    src/Mesh.cpp
    src/MeshOperations.cpp
    src/MeshSerializer.cpp
)
add_library(GPlatform::PrimitiveFactory ALIAS GPlatformPrimitiveFactory)
set_target_properties(GPlatformPrimitiveFactory PROPERTIES EXPORT_NAME PrimitiveFactory)
target_include_directories(GPlatformPrimitiveFactory PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(GPlatformPrimitiveFactory PUBLIC cxx_std_20)
target_compile_definitions(GPlatformPrimitiveFactory PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
    target_compile_options(GPlatformPrimitiveFactory PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()
install(TARGETS GPlatformPrimitiveFactory EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformPrimitiveFactoryTests tests/PrimitiveFactorySystemTests.cpp)
    target_link_libraries(GPlatformPrimitiveFactoryTests PRIVATE GPlatform::PrimitiveFactory)
    target_compile_options(GPlatformPrimitiveFactoryTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.PrimitiveFactory COMMAND GPlatformPrimitiveFactoryTests)
    set_tests_properties(GPlatform.PrimitiveFactory PROPERTIES
        LABELS "level4;geometry;primitive-factory;unit" TIMEOUT 60)
endif()
