if(NOT DEFINED GPLATFORM_AUDIO_SOURCE_DIR
        OR NOT DEFINED GPLATFORM_AUDIO_MATRIX_BINARY_DIR
        OR NOT DEFINED GPLATFORM_AUDIO_MINIAUDIO_INCLUDE_DIR)
    message(FATAL_ERROR "Audio generator matrix requires source, matrix binary, and miniaudio include paths.")
endif()

if(NOT IS_DIRECTORY "${GPLATFORM_AUDIO_SOURCE_DIR}")
    message(FATAL_ERROR "Audio source directory does not exist: ${GPLATFORM_AUDIO_SOURCE_DIR}")
endif()
if(NOT IS_DIRECTORY "${GPLATFORM_AUDIO_MINIAUDIO_INCLUDE_DIR}")
    message(FATAL_ERROR "miniaudio include directory does not exist: ${GPLATFORM_AUDIO_MINIAUDIO_INCLUDE_DIR}")
endif()

# Only generators with their native build tools installed on this host are added.
# The generator that configured the parent build is always included as a fallback.
set(_generators)

find_program(_ninja_executable NAMES ninja ninja-build)
if(_ninja_executable)
    list(APPEND _generators "Ninja" "Ninja Multi-Config")
endif()

if(WIN32)
    find_program(_nmake_executable NAMES nmake)
    if(_nmake_executable
            AND DEFINED GPLATFORM_AUDIO_CXX_COMPILER_ID
            AND GPLATFORM_AUDIO_CXX_COMPILER_ID STREQUAL "MSVC")
        list(APPEND _generators "NMake Makefiles")
    endif()

    find_program(_mingw_make_executable NAMES mingw32-make)
    if(_mingw_make_executable
            AND DEFINED GPLATFORM_AUDIO_CXX_COMPILER_ID
            AND GPLATFORM_AUDIO_CXX_COMPILER_ID STREQUAL "GNU")
        list(APPEND _generators "MinGW Makefiles")
    endif()

    # Avoid the parenthesized ProgramFiles(x86) environment-variable name:
    # CMP0053 treats that legacy reference differently across CMake versions.
    # ProgramFiles/ProgramW6432 cover the standard 64-bit VS installation path;
    # find_program still searches PATH and its platform defaults as fallbacks.
    find_program(_vswhere_executable NAMES vswhere
        PATHS
            "$ENV{ProgramFiles}/Microsoft Visual Studio/Installer"
            "$ENV{ProgramW6432}/Microsoft Visual Studio/Installer")
    if(_vswhere_executable)
        execute_process(
            COMMAND "${_vswhere_executable}" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationVersion
            OUTPUT_VARIABLE _visual_studio_version
            OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE _vswhere_result)
        if(_vswhere_result EQUAL 0 AND _visual_studio_version MATCHES "^17\\.")
            list(APPEND _generators "Visual Studio 17 2022")
        endif()
    endif()
elseif(APPLE)
    find_program(_make_executable NAMES make gmake)
    if(_make_executable)
        list(APPEND _generators "Unix Makefiles")
    endif()
    find_program(_xcodebuild_executable NAMES xcodebuild)
    if(_xcodebuild_executable)
        list(APPEND _generators "Xcode")
    endif()
else()
    find_program(_make_executable NAMES make gmake)
    if(_make_executable)
        list(APPEND _generators "Unix Makefiles")
    endif()
endif()

if(DEFINED GPLATFORM_AUDIO_PARENT_GENERATOR AND NOT GPLATFORM_AUDIO_PARENT_GENERATOR STREQUAL "")
    list(APPEND _generators "${GPLATFORM_AUDIO_PARENT_GENERATOR}")
endif()
list(REMOVE_DUPLICATES _generators)

if(NOT _generators)
    message(FATAL_ERROR "No supported CMake generator/build tool was detected.")
endif()

file(MAKE_DIRECTORY "${GPLATFORM_AUDIO_MATRIX_BINARY_DIR}")
message(STATUS "GPlatform audio CMake generator matrix: ${_generators}")

foreach(_generator IN LISTS _generators)
    string(MAKE_C_IDENTIFIER "${_generator}" _generator_id)
    set(_build_dir "${GPLATFORM_AUDIO_MATRIX_BINARY_DIR}/${_generator_id}")
    file(REMOVE_RECURSE "${_build_dir}")
    set(_configure_command
        "${CMAKE_COMMAND}"
        -S "${GPLATFORM_AUDIO_SOURCE_DIR}"
        -B "${_build_dir}"
        -G "${_generator}"
        -DGPLATFORM_AUDIO_ONLY_BUILD=ON
        -DGPLATFORM_BUILD_TESTS=OFF
        -DGPLATFORM_AUDIO_BUILD_TESTS=OFF
        "-DGPLATFORM_MINIAUDIO_INCLUDE_DIR=${GPLATFORM_AUDIO_MINIAUDIO_INCLUDE_DIR}"
        -DCMAKE_BUILD_TYPE=Release)

    # IDE generators select their compiler from the installed IDE. Other
    # generators reuse the exact compiler selected by the parent configure.
    if(DEFINED GPLATFORM_AUDIO_CXX_COMPILER
            AND NOT GPLATFORM_AUDIO_CXX_COMPILER STREQUAL ""
            AND NOT _generator MATCHES "^(Visual Studio|Xcode)")
        list(APPEND _configure_command "-DCMAKE_CXX_COMPILER=${GPLATFORM_AUDIO_CXX_COMPILER}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_VCPKG_INSTALLED_DIR AND NOT GPLATFORM_AUDIO_VCPKG_INSTALLED_DIR STREQUAL "")
        list(APPEND _configure_command "-DVCPKG_INSTALLED_DIR=${GPLATFORM_AUDIO_VCPKG_INSTALLED_DIR}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_VCPKG_TARGET_TRIPLET AND NOT GPLATFORM_AUDIO_VCPKG_TARGET_TRIPLET STREQUAL "")
        list(APPEND _configure_command "-DVCPKG_TARGET_TRIPLET=${GPLATFORM_AUDIO_VCPKG_TARGET_TRIPLET}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_TOOLCHAIN_FILE AND NOT GPLATFORM_AUDIO_TOOLCHAIN_FILE STREQUAL "")
        list(APPEND _configure_command "-DCMAKE_TOOLCHAIN_FILE=${GPLATFORM_AUDIO_TOOLCHAIN_FILE}")
    endif()
    if("${_generator}" STREQUAL "${GPLATFORM_AUDIO_PARENT_GENERATOR}")
        if(DEFINED GPLATFORM_AUDIO_PARENT_GENERATOR_PLATFORM
                AND NOT GPLATFORM_AUDIO_PARENT_GENERATOR_PLATFORM STREQUAL "")
            list(APPEND _configure_command -A "${GPLATFORM_AUDIO_PARENT_GENERATOR_PLATFORM}")
        endif()
        if(DEFINED GPLATFORM_AUDIO_PARENT_GENERATOR_TOOLSET
                AND NOT GPLATFORM_AUDIO_PARENT_GENERATOR_TOOLSET STREQUAL "")
            list(APPEND _configure_command -T "${GPLATFORM_AUDIO_PARENT_GENERATOR_TOOLSET}")
        endif()
    endif()

    message(STATUS "Configuring GPlatform audio with generator: ${_generator}")
    execute_process(COMMAND ${_configure_command} RESULT_VARIABLE _configure_result)
    if(NOT _configure_result EQUAL 0)
        message(FATAL_ERROR "Audio configure failed for generator '${_generator}' (exit ${_configure_result}).")
    endif()

    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${_build_dir}" --config Release --parallel 2
        RESULT_VARIABLE _build_result)
    if(NOT _build_result EQUAL 0)
        message(FATAL_ERROR "Audio build failed for generator '${_generator}' (exit ${_build_result}).")
    endif()

    set(_install_test_command
        "${CMAKE_COMMAND}"
        "-DGPLATFORM_AUDIO_TEST_BINARY_DIR=${_build_dir}"
        "-DGPLATFORM_AUDIO_SOURCE_DIR=${GPLATFORM_AUDIO_SOURCE_DIR}"
        "-DGPLATFORM_AUDIO_TEST_CONFIG=Release"
        "-DGPLATFORM_AUDIO_TEST_GENERATOR=${_generator}"
        "-DGPLATFORM_AUDIO_TEST_CROSSCOMPILING=OFF")
    if("${_generator}" STREQUAL "${GPLATFORM_AUDIO_PARENT_GENERATOR}")
        if(DEFINED GPLATFORM_AUDIO_PARENT_GENERATOR_PLATFORM
                AND NOT GPLATFORM_AUDIO_PARENT_GENERATOR_PLATFORM STREQUAL "")
            list(APPEND _install_test_command "-DGPLATFORM_AUDIO_TEST_GENERATOR_PLATFORM=${GPLATFORM_AUDIO_PARENT_GENERATOR_PLATFORM}")
        endif()
        if(DEFINED GPLATFORM_AUDIO_PARENT_GENERATOR_TOOLSET
                AND NOT GPLATFORM_AUDIO_PARENT_GENERATOR_TOOLSET STREQUAL "")
            list(APPEND _install_test_command "-DGPLATFORM_AUDIO_TEST_GENERATOR_TOOLSET=${GPLATFORM_AUDIO_PARENT_GENERATOR_TOOLSET}")
        endif()
    endif()
    if(DEFINED GPLATFORM_AUDIO_CXX_COMPILER
            AND NOT GPLATFORM_AUDIO_CXX_COMPILER STREQUAL ""
            AND NOT _generator MATCHES "^(Visual Studio|Xcode)")
        list(APPEND _install_test_command "-DGPLATFORM_AUDIO_TEST_CXX_COMPILER=${GPLATFORM_AUDIO_CXX_COMPILER}")
    endif()
    if(DEFINED GPLATFORM_AUDIO_TOOLCHAIN_FILE AND NOT GPLATFORM_AUDIO_TOOLCHAIN_FILE STREQUAL "")
        list(APPEND _install_test_command "-DGPLATFORM_AUDIO_TEST_TOOLCHAIN_FILE=${GPLATFORM_AUDIO_TOOLCHAIN_FILE}")
    endif()
    execute_process(
        COMMAND ${_install_test_command}
            -P "${GPLATFORM_AUDIO_SOURCE_DIR}/Levels/Level_7_Audio_Engine_and_Audio_Workstation/Engine/CMakeTests/VerifyInstallExport.cmake"
        RESULT_VARIABLE _install_consumer_result)
    if(NOT _install_consumer_result EQUAL 0)
        message(FATAL_ERROR "Audio install/external-consumer verification failed for generator '${_generator}' (exit ${_install_consumer_result}).")
    endif()
endforeach()
