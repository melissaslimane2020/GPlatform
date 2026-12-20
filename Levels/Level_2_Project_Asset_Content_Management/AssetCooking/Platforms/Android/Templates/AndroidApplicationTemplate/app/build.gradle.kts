plugins {
    id("com.android.application")
}

android {
    namespace = "com.gplatform.exportedgame"
    compileSdk = 36
    ndkVersion = "28.2.13676358"

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    defaultConfig {
        applicationId = "com.gplatform.exportedgame"
        minSdk = 29
        targetSdk = 36
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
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
            // AGP must mark the native app variant as debuggable for LLDB attach.
            // This is deliberately scoped to Debug and never inherited by Release.
            isJniDebuggable = true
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
        create("profile") {
            // Low-overhead profiling build: optimized and non-debuggable, with shell
            // profiling enabled only by the profile source-set manifest overlay.
            // Use Debug for LLDB/JNI attach and deep debugger-only inspection.
            initWith(getByName("release"))
            isMinifyEnabled = false
            isDebuggable = false
            isJniDebuggable = false
            applicationIdSuffix = ".profile"
            signingConfig = signingConfigs.getByName("debug")
            matchingFallbacks += listOf("release")
            ndk {
                debugSymbolLevel = "FULL"
            }
            externalNativeBuild {
                cmake {
                    cppFlags += listOf("-O2", "-g", "-DGPLATFORM_GPU_PROFILING=1")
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
    androidTestImplementation("androidx.test:runner:1.6.2")
    androidTestImplementation("androidx.test:rules:1.6.1")
    androidTestImplementation("androidx.test.ext:junit:1.2.1")
}

// The export manifest is the source of truth for ABI/native artifact identity.
// Fail before AGP packaging if the staged .so files drift from their verified hashes.
val gplatformRuntimeManifest = layout.projectDirectory.file(
    "src/main/assets/gplatform/gplatform-runtime-manifest.json"
)
val gplatformJniLibsDirectory = layout.projectDirectory.dir("src/main/jniLibs")

val verifyGPlatformNativeArtifacts = tasks.register("verifyGPlatformNativeArtifacts") {
    group = "verification"
    description = "Verifies staged Android native libraries against the Level 2 runtime manifest."
    inputs.file(gplatformRuntimeManifest)
    inputs.dir(gplatformJniLibsDirectory)

    doLast {
        val manifestFile = gplatformRuntimeManifest.asFile
        if (!manifestFile.isFile) {
            throw GradleException("Missing GPlatform runtime manifest: $manifestFile")
        }
        val manifest = groovy.json.JsonSlurper().parse(manifestFile) as? Map<*, *>
            ?: throw GradleException("GPlatform runtime manifest root must be an object.")
        val android = manifest["android"] as? Map<*, *>
            ?: throw GradleException("GPlatform runtime manifest has no android object.")
        val abis = android["abis"] as? List<*>
            ?: throw GradleException("GPlatform runtime manifest has no ABI list.")
        val librariesByAbi = manifest["nativeLibraries"] as? Map<*, *>
            ?: throw GradleException("GPlatform runtime manifest has no nativeLibraries map.")
        val expectedAbis = abis.map {
            it as? String ?: throw GradleException("GPlatform ABI entries must be strings.")
        }.toSet()
        if (expectedAbis.isEmpty() || expectedAbis.size != abis.size) {
            throw GradleException("GPlatform ABI list must be non-empty and unique.")
        }
        if (librariesByAbi.keys.filterIsInstance<String>().toSet() != expectedAbis) {
            throw GradleException("Native library ABI keys do not exactly match the runtime manifest ABI list.")
        }

        val jniRoot = gplatformJniLibsDirectory.asFile.canonicalFile
        val expectedFiles = mutableSetOf<String>()
        for (abi in expectedAbis) {
            val records = librariesByAbi[abi] as? List<*>
                ?: throw GradleException("No native library records declared for ABI $abi.")
            if (records.isEmpty()) {
                throw GradleException("Native library list is empty for ABI $abi.")
            }
            for (recordValue in records) {
                val record = recordValue as? Map<*, *>
                    ?: throw GradleException("Native library record for $abi must be an object.")
                val name = record["name"] as? String
                    ?: throw GradleException("Native library name is missing for $abi.")
                val digest = record["sha256"] as? String
                    ?: throw GradleException("Native library SHA-256 is missing for $abi.")
                val packagedPath = record["packagedPath"] as? String
                    ?: throw GradleException("Native library packagedPath is missing for $abi.")
                if (!name.matches(Regex("lib[A-Za-z0-9_.+-]+\\.so")) ||
                    !digest.matches(Regex("[0-9a-f]{64}")) ||
                    packagedPath != "jniLibs/$abi/$name") {
                    throw GradleException("Unsafe or inconsistent native library declaration: $abi/$name.")
                }
                val library = java.io.File(jniRoot, "$abi/$name").canonicalFile
                if (!library.toPath().startsWith(jniRoot.toPath()) || !library.isFile) {
                    throw GradleException("Native library is missing or escapes jniLibs: $abi/$name.")
                }
                val messageDigest = java.security.MessageDigest.getInstance("SHA-256")
                library.inputStream().buffered().use { stream ->
                    val buffer = ByteArray(64 * 1024)
                    while (true) {
                        val count = stream.read(buffer)
                        if (count < 0) break
                        messageDigest.update(buffer, 0, count)
                    }
                }
                val actualDigest = messageDigest.digest()
                    .joinToString("") { "%02x".format(it) }
                if (!expectedFiles.add("$abi/$name")) {
                    throw GradleException("Duplicate native library declaration: $abi/$name.")
                }
                if (actualDigest != digest) {
                    throw GradleException("Native library SHA-256 mismatch: $abi/$name.")
                }
            }
        }

        val actualFiles = if (jniRoot.isDirectory) {
            jniRoot.walkTopDown().filter { it.isFile && it.name.endsWith(".so") }
                .map { it.relativeTo(jniRoot).invariantSeparatorsPath }.toSet()
        } else {
            emptySet()
        }
        if (actualFiles != expectedFiles) {
            val missing = expectedFiles - actualFiles
            val unexpected = actualFiles - expectedFiles
            throw GradleException("Native library set differs from export manifest. Missing=$missing; unexpected=$unexpected")
        }
    }
}

tasks.configureEach {
    if (name == "preBuild") {
        dependsOn(verifyGPlatformNativeArtifacts)
    }
}
