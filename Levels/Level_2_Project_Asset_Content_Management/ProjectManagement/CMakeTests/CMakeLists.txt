# Test targets owned by Level_2_Project_Asset_Content_Management / ProjectManagement; included only by the repository test configuration.

    add_executable(GPlatformProjectPersistenceTests ${PROJECT_SOURCE_DIR}/Levels/Level_2_Project_Asset_Content_Management/ProjectManagement/tests/ProjectPersistenceTests.cpp)
    target_compile_definitions(GPlatformProjectPersistenceTests PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(GPlatformProjectPersistenceTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    target_link_libraries(GPlatformProjectPersistenceTests PRIVATE GPlatformRuntime ole32)
    add_test(NAME GPlatform.ProjectPersistence COMMAND GPlatformProjectPersistenceTests)
