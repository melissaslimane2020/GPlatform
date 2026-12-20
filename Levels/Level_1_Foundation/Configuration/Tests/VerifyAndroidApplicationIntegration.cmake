cmake_minimum_required(VERSION 3.20)

# This is a source-integration contract test. It verifies that the generated
# Android application packages the Java bridge in its normal main source set
# and initializes JNI before handing control to the runtime. It is not a
# substitute for connected Android instrumentation or a device JNI round-trip.

set(_template_root "${CMAKE_CURRENT_LIST_DIR}/../../../Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate")
set(_gradle "${_template_root}/app/build.gradle.kts")
set(_java_bridge "${_template_root}/app/src/main/java/com/gplatform/configuration/ConfigurationSecretBridge.java")
set(_native_host "${_template_root}/app/src/main/cpp/GameActivityHost.cpp")

foreach(_required IN ITEMS "${_gradle}" "${_java_bridge}" "${_native_host}")
    if(NOT EXISTS "${_required}")
        message(FATAL_ERROR "Android Configuration integration source is missing: ${_required}")
    endif()
endforeach()

file(READ "${_gradle}" _gradle_content)
file(READ "${_native_host}" _native_content)

# app/src/main/java is an Android Gradle Plugin source-set convention. The
# bridge must remain there; an alternate/excluding source-set configuration
# would need an explicit, separately verified inclusion.
if(_gradle_content MATCHES "sourceSets[ \t\r\n]*\\{")
    message(FATAL_ERROR
        "Android template customizes sourceSets; verify explicit inclusion of ConfigurationSecretBridge.java.")
endif()

string(FIND "${_native_content}" "initializeConfigurationSecretBridge(app)" _initialize_at)
string(FIND "${_native_content}" "api->create(&hostInfo, &runtime)" _runtime_create_at)
if(_initialize_at EQUAL -1 OR _runtime_create_at EQUAL -1 OR
   NOT _initialize_at LESS _runtime_create_at)
    message(FATAL_ERROR
        "Android Keystore JNI initialization must occur before runtime creation can load or save configuration.")
endif()

if(NOT _native_content MATCHES "Android Keystore bridge initialization failed; secret configuration operations will fail closed")
    message(FATAL_ERROR
        "Android bridge initialization failure must remain fail-closed for secret operations.")
endif()

message(STATUS
    "Android Configuration source integration is present and JNI initialization precedes runtime creation (static contract only).")
