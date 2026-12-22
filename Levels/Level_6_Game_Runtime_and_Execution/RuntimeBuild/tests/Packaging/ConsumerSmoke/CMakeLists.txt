cmake_minimum_required(VERSION 3.25)
project(GPlatformRuntimeInstalledConsumer LANGUAGES CXX)

find_package(GPlatformRuntime CONFIG REQUIRED)

add_executable(gplatform_runtime_installed_consumer main.cpp)
target_compile_features(gplatform_runtime_installed_consumer PRIVATE cxx_std_20)
target_link_libraries(gplatform_runtime_installed_consumer PRIVATE
    GPlatform::Runtime
    GPlatform::LocalizationEditor
    GPlatform::TimelinePlaybackRuntime
    GPlatform::ConditionalCommandExecution
    GPlatform::WorldSystemScheduler
)
