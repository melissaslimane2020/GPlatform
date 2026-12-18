plugins {
    id("com.android.application")
}

android {
    namespace = "com.gplatform.exportedgame"
    compileSdk = 36
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "com.gplatform.exportedgame"
        minSdk = 29
        targetSdk = 36
        versionCode = 1
        versionName = "1.0"

        ndk {
            abiFilters += listOf("arm64-v8a", "x86_64")
        }

        externalNativeBuild {
            cmake {
                cppFlags += listOf("-std=c++20", "-fexceptions", "-frtti")
            }
        }
    }

    buildFeatures {
        prefab = true
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.31.6"
        }
    }

    buildTypes {
        debug {
            applicationIdSuffix = ".debug"
            isDebuggable = true
            externalNativeBuild {
                cmake {
                    cppFlags += listOf("-O0", "-g3")
                }
            }
        }
        release {
            isMinifyEnabled = false
            isDebuggable = false
            ndk {
                // Keep a FULL native symbol archive for post-mortem symbolication.
                // The archive is versioned with this exact release output.
                debugSymbolLevel = "FULL"
            }
            externalNativeBuild {
                cmake {
                    cppFlags += listOf("-O2", "-g")
                }
            }
        }
    }

    packaging {
        jniLibs {
            useLegacyPackaging = false
        }
    }
}

dependencies {
    implementation("androidx.games:games-activity:4.4.2")
}
