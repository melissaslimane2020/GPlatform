add_executable(GPlatformWorldPersistenceBenchmark
    WorldPersistenceBenchmark.cpp)
target_compile_features(GPlatformWorldPersistenceBenchmark PRIVATE cxx_std_20)
target_compile_definitions(GPlatformWorldPersistenceBenchmark PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
    target_compile_options(GPlatformWorldPersistenceBenchmark PRIVATE /W4 /permissive- /Zc:__cplusplus /utf-8 /UNDEBUG)
endif()
target_link_libraries(GPlatformWorldPersistenceBenchmark PRIVATE GPlatformRuntime)
