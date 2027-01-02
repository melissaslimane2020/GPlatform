# Test targets owned by Level_3_3D_World_and_Scenes / ECSWorld; included only by the repository test configuration.

    add_executable(GPlatformUnknownComponentPreservationTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/tests/UnknownComponentPreservationTests.cpp
    )
    target_compile_definitions(GPlatformUnknownComponentPreservationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformUnknownComponentPreservationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformUnknownComponentPreservationTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.UnknownComponentPreservation COMMAND GPlatformUnknownComponentPreservationTests)
    set_tests_properties(GPlatform.UnknownComponentPreservation PROPERTIES LABELS "scene;serialization;compatibility" TIMEOUT 60)

    add_executable(GPlatformComponentReflectionTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/tests/ComponentReflectionTests.cpp
    )
    target_compile_options(GPlatformComponentReflectionTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformComponentReflectionTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ComponentReflection COMMAND GPlatformComponentReflectionTests)

    add_executable(GPlatformECSMutationDuringUpdateTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/tests/ECSMutationDuringUpdateTests.cpp
    )
    target_include_directories(GPlatformECSMutationDuringUpdateTests PRIVATE
        
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/include"
    )
    target_compile_definitions(GPlatformECSMutationDuringUpdateTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformECSMutationDuringUpdateTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformECSMutationDuringUpdateTests PRIVATE GPlatformRuntime)
    add_test(NAME GPlatform.ECSMutationDuringUpdate COMMAND GPlatformECSMutationDuringUpdateTests)

if(GPLATFORM_BUILD_STRESS_TESTS)
    add_executable(GPlatformECSStressIntegrationTests
        ${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/ECSWorld/tests/ECSStressIntegrationTests.cpp
    )
    target_compile_definitions(GPlatformECSStressIntegrationTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_include_directories(GPlatformECSStressIntegrationTests PRIVATE
        "${PROJECT_SOURCE_DIR}/Levels/Level_3_3D_World_and_Scenes/EntityRelationshipManager/include"
    )
    target_compile_options(GPlatformECSStressIntegrationTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformECSStressIntegrationTests PRIVATE GPlatformRuntime)
    if(GPLATFORM_SANITIZER STREQUAL "ADDRESS")
        target_compile_options(GPlatformECSStressIntegrationTests PRIVATE /fsanitize=address)
        target_link_options(GPlatformECSStressIntegrationTests PRIVATE /fsanitize=address)
    endif()
    add_test(NAME GPlatform.ECSStressIntegration COMMAND GPlatformECSStressIntegrationTests)
    set_tests_properties(GPlatform.ECSStressIntegration PROPERTIES LABELS "stress;ecs;integration" TIMEOUT 120)
endif()
