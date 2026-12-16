add_library(GPlatformCommandHistoryStore INTERFACE)
target_include_directories(GPlatformCommandHistoryStore INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(GPlatformCommandHistoryStore INTERFACE cxx_std_20)

if(GPLATFORM_BUILD_TESTS)
    add_executable(GPlatformCommandHistoryStoreTests
        tests/CommandHistoryStoreTests.cpp)
    target_link_libraries(GPlatformCommandHistoryStoreTests PRIVATE GPlatformCommandHistoryStore)
    if(MSVC)
        target_compile_options(GPlatformCommandHistoryStoreTests PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
    else()
        target_compile_options(GPlatformCommandHistoryStoreTests PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    endif()
    add_test(NAME GPlatform.CommandHistoryStore COMMAND GPlatformCommandHistoryStoreTests)
    set_tests_properties(GPlatform.CommandHistoryStore PROPERTIES
        LABELS "commands;history;persistence" TIMEOUT 30)
endif()
