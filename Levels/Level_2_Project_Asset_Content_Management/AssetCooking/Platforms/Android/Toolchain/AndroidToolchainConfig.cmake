# This file configures project-owned Android build defaults.
# CMake's Android toolchain file itself is supplied by the installed NDK:
#   <ANDROID_NDK>/build/cmake/android.toolchain.cmake
#
# The exporter must pass -DCMAKE_TOOLCHAIN_FILE=<that path> when configuring
# an Android target. Do not vendor or copy the NDK toolchain into GPlatform.

set(GPLATFORM_ANDROID_DEFAULT_ABIS "arm64-v8a" CACHE STRING
    "Default Android ABIs for native game exports")
set(GPLATFORM_ANDROID_DEFAULT_API_LEVEL 29 CACHE STRING
    "Minimum Android API level for the initial native game target")

if(NOT ANDROID)
    message(STATUS
        "GPlatform Android defaults loaded; configure with the NDK Android toolchain to build Android targets.")
endif()
