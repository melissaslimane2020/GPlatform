add_library(GPlatformWorldStreaming STATIC
    SpatialIndex/WorldSpatialIndex.cpp
)
add_library(GPlatform::WorldStreaming ALIAS GPlatformWorldStreaming)

target_include_directories(GPlatformWorldStreaming
    PUBLIC
        "${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/AssetRegistry/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldStreaming/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/WorldStreaming/SpatialIndex/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SystemScheduler/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/SceneManager/include"
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/TransformSystem/include"
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/Levels/Level_1_Foundation/EventBus/include>"
)
target_compile_features(GPlatformWorldStreaming PUBLIC cxx_std_20)

if(MSVC)
    target_compile_options(GPlatformWorldStreaming PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8)
    if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
        target_compile_options(GPlatformWorldStreaming PRIVATE /WX)
    endif()
endif()

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformWorldSpatialIndexTests
        tests/WorldSpatialIndexTests.cpp
    )
    target_link_libraries(GPlatformWorldSpatialIndexTests PRIVATE GPlatform::WorldStreaming GPlatformRuntime GPlatformLevel1EventBus)
    if(MSVC)
        target_compile_options(GPlatformWorldSpatialIndexTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
        if(GPLATFORM_ENABLE_WARNINGS_AS_ERRORS)
            target_compile_options(GPlatformWorldSpatialIndexTests PRIVATE /WX)
        endif()
    endif()
    add_test(NAME GPlatform.WorldSpatialIndex COMMAND GPlatformWorldSpatialIndexTests)
    set_tests_properties(GPlatform.WorldSpatialIndex PROPERTIES
        LABELS "world;spatial-index;streaming;visibility"
        TIMEOUT 30
    )
endif()
