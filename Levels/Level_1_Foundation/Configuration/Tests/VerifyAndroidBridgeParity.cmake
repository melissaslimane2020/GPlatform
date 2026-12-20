cmake_minimum_required(VERSION 3.20)

set(_canonical "${CMAKE_CURRENT_LIST_DIR}/../src/Platform/Android/java/com/gplatform/configuration/ConfigurationSecretBridge.java")
set(_template "${CMAKE_CURRENT_LIST_DIR}/../../../Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate/app/src/main/java/com/gplatform/configuration/ConfigurationSecretBridge.java")

if(NOT EXISTS "${_canonical}")
    message(FATAL_ERROR "Canonical Android Keystore bridge source is missing: ${_canonical}")
endif()
if(NOT EXISTS "${_template}")
    message(FATAL_ERROR "Exported Android template Keystore bridge source is missing: ${_template}")
endif()

file(READ "${_canonical}" _canonical_content)
file(READ "${_template}" _template_content)
if(NOT _canonical_content STREQUAL _template_content)
    message(FATAL_ERROR
        "Android Keystore bridge drift detected. The exported template must contain the exact canonical bridge implementation.")
endif()

message(STATUS "Canonical and exported Android Keystore bridge sources are identical.")
