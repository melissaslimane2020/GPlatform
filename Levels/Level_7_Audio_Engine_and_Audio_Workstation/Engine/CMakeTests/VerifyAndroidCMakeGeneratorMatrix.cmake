if(NOT DEFINED GPLATFORM_AUDIO_SOURCE_DIR
        OR NOT DEFINED GPLATFORM_AUDIO_ANDROID_MATRIX_BINARY_DIR
        OR NOT DEFINED GPLATFORM_AUDIO_ANDROID_NDK
        OR NOT DEFINED GPLATFORM_AUDIO_ANDROID_TOOLCHAIN_FILE
        OR NOT DEFINED GPLATFORM_AUDIO_ANDROID_ABI)
    message(FATAL_ERROR "Android audio generator matrix is missing source, build, NDK, toolchain, or ABI inputs.")
endif()

if(NOT IS_DIRECTORY "${GPLATFORM_AUDIO_ANDROID_NDK}")
    message(FATAL_ERROR "Android NDK directory does not exist: ${GPLATFORM_AUDIO_ANDROID_NDK}")
endif()
if(NOT EXISTS "${GPLATFORM_AUDIO_ANDROID_TOOLCHAIN_FILE}")
    message(FATAL_ERROR "Android CMake toolchain does not exist: ${GPLATFORM_AUDIO_ANDROID_TOOLCHAIN_FILE}")
endif()

# Android NDK CMake supports Ninja and the platform's native make generator.
# Keep the parent's generator in the matrix even if it is not found by PATH.
set(_generators)
find_program(_ninja_executable NAMES ninja ninja-build)
if(_ninja_executable)
    list(APPEND _generators "Ninja")
endif()
if(WIN32)
    find_program(_nmake_executable NAMES nmake)
    if(_nmake_executable)
        list(APPEND _generators "NMake Makefiles")
    endif()
else()
    find_program(_make_executable NAMES make gmake)
    if(_make_executable)
        list(APPEND _generators "Unix Makefiles")
    endif()
endif()
if(DEFINED GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR
        AND NOT GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR STREQUAL "")
    list(APPEND _generators "${GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR}")
endif()
list(REMOVE_DUPLICATES _generators)
if(NOT _generators)
    message(FATAL_ERROR "No Android-compatible CMake generator/build tool was detected.")
endif()

file(MAKE_DIRECTORY "${GPLATFORM_AUDIO_ANDROID_MATRIX_BINARY_DIR}")
message(STATUS "GPlatform Android audio CMake generator matrix: ${_generators}")

foreach(_generator IN LISTS _generators)
    string(MAKE_C_IDENTIFIER "${_generator}" _generator_id)
    set(_build_dir "${GPLATFORM_AUDIO_ANDROID_MATRIX_BINARY_DIR}/${_generator_id}")
    file(REMOVE_RECURSE "${_build_dir}")

    set(_configure_command
        "${CMAKE_COMMAND}"
        -S "${GPLATFORM_AUDIO_SOURCE_DIR}"
        -B "${_build_dir}"
        -G "${_generator}"
        -DGPLATFORM_ANDROID_NATIVE_BUILD=ON
        -DGPLATFORM_BUILD_TESTS=OFF
        -DBUILD_TESTING=OFF
        -DGPLATFORM_AUDIO_BUILD_TESTS=OFF
        "-DCMAKE_TOOLCHAIN_FILE=${GPLATFORM_AUDIO_ANDROID_TOOLCHAIN_FILE}"
        "-DCMAKE_ANDROID_NDK=${GPLATFORM_AUDIO_ANDROID_NDK}"
        "-DANDROID_ABI=${GPLATFORM_AUDIO_ANDROID_ABI}"
        -DANDROID_STL=c++_shared
        -DCMAKE_BUILD_TYPE=Release)
    if(DEFINED GPLATFORM_AUDIO_ANDROID_PLATFORM AND NOT GPLATFORM_AUDIO_ANDROID_PLATFORM STREQUAL "")
        list(APPEND _configure_command "-DANDROID_PLATFORM=${GPLATFORM_AUDIO_ANDROID_PLATFORM}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_ANDROID_VCPKG_INSTALLED_DIR
            AND NOT GPLATFORM_AUDIO_ANDROID_VCPKG_INSTALLED_DIR STREQUAL "")
        list(APPEND _configure_command "-DVCPKG_INSTALLED_DIR=${GPLATFORM_AUDIO_ANDROID_VCPKG_INSTALLED_DIR}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_ANDROID_VCPKG_CHAINLOAD_TOOLCHAIN_FILE
            AND NOT GPLATFORM_AUDIO_ANDROID_VCPKG_CHAINLOAD_TOOLCHAIN_FILE STREQUAL "")
        list(APPEND _configure_command "-DVCPKG_CHAINLOAD_TOOLCHAIN_FILE=${GPLATFORM_AUDIO_ANDROID_VCPKG_CHAINLOAD_TOOLCHAIN_FILE}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_ANDROID_VCPKG_TARGET_TRIPLET
            AND NOT GPLATFORM_AUDIO_ANDROID_VCPKG_TARGET_TRIPLET STREQUAL "")
        list(APPEND _configure_command "-DVCPKG_TARGET_TRIPLET=${GPLATFORM_AUDIO_ANDROID_VCPKG_TARGET_TRIPLET}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_ANDROID_VCPKG_HOST_TRIPLET
            AND NOT GPLATFORM_AUDIO_ANDROID_VCPKG_HOST_TRIPLET STREQUAL "")
        list(APPEND _configure_command "-DVCPKG_HOST_TRIPLET=${GPLATFORM_AUDIO_ANDROID_VCPKG_HOST_TRIPLET}")
    endif()
    if("${_generator}" STREQUAL "${GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR}")
        if(DEFINED GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR_PLATFORM
                AND NOT GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR_PLATFORM STREQUAL "")
            list(APPEND _configure_command -A "${GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR_PLATFORM}")
        endif()
        if(DEFINED GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR_TOOLSET
                AND NOT GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR_TOOLSET STREQUAL "")
            list(APPEND _configure_command -T "${GPLATFORM_AUDIO_ANDROID_PARENT_GENERATOR_TOOLSET}")
        endif()
    endif()

    message(STATUS "Configuring Android native graph with generator: ${_generator}")
    execute_process(COMMAND ${_configure_command} RESULT_VARIABLE _configure_result)
    if(NOT _configure_result EQUAL 0)
        message(FATAL_ERROR "Android configure failed for generator '${_generator}' (exit ${_configure_result}).")
    endif()

    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${_build_dir}"
            --target GPlatformAndroidNativeArtifacts GPlatformAudioScripting GPlatformAudioWorkstation
            --config Release --parallel 2
        RESULT_VARIABLE _build_result)
    if(NOT _build_result EQUAL 0)
        message(FATAL_ERROR "Android native build failed for generator '${_generator}' (exit ${_build_result}).")
    endif()

    set(_install_test_command
        "${CMAKE_COMMAND}"
        "-DGPLATFORM_AUDIO_TEST_BINARY_DIR=${_build_dir}"
        "-DGPLATFORM_AUDIO_SOURCE_DIR=${GPLATFORM_AUDIO_SOURCE_DIR}"
        "-DGPLATFORM_AUDIO_TEST_CONFIG=Release"
        "-DGPLATFORM_AUDIO_TEST_GENERATOR=${_generator}"
        "-DGPLATFORM_AUDIO_TEST_TOOLCHAIN_FILE=${GPLATFORM_AUDIO_ANDROID_TOOLCHAIN_FILE}"
        "-DGPLATFORM_AUDIO_TEST_ANDROID_NDK=${GPLATFORM_AUDIO_ANDROID_NDK}"
        "-DGPLATFORM_AUDIO_TEST_ANDROID_ABI=${GPLATFORM_AUDIO_ANDROID_ABI}"
        "-DGPLATFORM_AUDIO_TEST_ANDROID_STL=c++_shared"
        "-DGPLATFORM_AUDIO_TEST_EXPECT_ANDROID=ON"
        "-DGPLATFORM_AUDIO_TEST_CROSSCOMPILING=ON")
    if(DEFINED GPLATFORM_AUDIO_ANDROID_PLATFORM AND NOT GPLATFORM_AUDIO_ANDROID_PLATFORM STREQUAL "")
        list(APPEND _install_test_command "-DGPLATFORM_AUDIO_TEST_ANDROID_PLATFORM=${GPLATFORM_AUDIO_ANDROID_PLATFORM}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_ANDROID_VCPKG_CHAINLOAD_TOOLCHAIN_FILE
            AND NOT GPLATFORM_AUDIO_ANDROID_VCPKG_CHAINLOAD_TOOLCHAIN_FILE STREQUAL "")
        list(APPEND _install_test_command "-DGPLATFORM_AUDIO_TEST_VCPKG_CHAINLOAD_TOOLCHAIN_FILE=${GPLATFORM_AUDIO_ANDROID_VCPKG_CHAINLOAD_TOOLCHAIN_FILE}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_ANDROID_VCPKG_TARGET_TRIPLET
            AND NOT GPLATFORM_AUDIO_ANDROID_VCPKG_TARGET_TRIPLET STREQUAL "")
        list(APPEND _install_test_command "-DGPLATFORM_AUDIO_TEST_VCPKG_TARGET_TRIPLET=${GPLATFORM_AUDIO_ANDROID_VCPKG_TARGET_TRIPLET}")
    endif()
    execute_process(
        COMMAND ${_install_test_command}
            -P "${GPLATFORM_AUDIO_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/CMakeTests/VerifyInstallExport.cmake"
        RESULT_VARIABLE _consumer_result)
    if(NOT _consumer_result EQUAL 0)
        message(FATAL_ERROR "Android install/external-consumer verification failed for generator '${_generator}' (exit ${_consumer_result}).")
    endif()
endforeach()
