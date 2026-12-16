add_library(GPlatformGeometryUndoRedo STATIC src/UndoRedoStack.cpp)
add_library(GPlatform::GeometryUndoRedo ALIAS GPlatformGeometryUndoRedo)
set_target_properties(GPlatformGeometryUndoRedo PROPERTIES EXPORT_NAME GeometryUndoRedo)
target_include_directories(GPlatformGeometryUndoRedo PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(GPlatformGeometryUndoRedo PUBLIC cxx_std_20)
target_compile_definitions(GPlatformGeometryUndoRedo PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(GPlatformGeometryUndoRedo PUBLIC GPlatform::PrimitiveFactory)
if(MSVC)
    target_compile_options(GPlatformGeometryUndoRedo PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()
install(TARGETS GPlatformGeometryUndoRedo EXPORT GPlatformRuntimeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformGeometryUndoRedoTests tests/GeometryUndoRedoSystemTests.cpp)
    target_link_libraries(GPlatformGeometryUndoRedoTests PRIVATE GPlatform::GeometryUndoRedo)
    target_compile_options(GPlatformGeometryUndoRedoTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    add_test(NAME GPlatform.GeometryUndoRedo COMMAND GPlatformGeometryUndoRedoTests)
    set_tests_properties(GPlatform.GeometryUndoRedo PROPERTIES LABELS "level4;geometry;undo-redo;unit" TIMEOUT 60)
endif()
