#!/usr/bin/env python3
"""Level 2 Android project generator. Standard-library only; no editor/runtime dependencies."""
from __future__ import annotations
import argparse, hashlib, html, json, os, re, shutil, subprocess, sys, tempfile, urllib.request, zipfile
from pathlib import Path, PurePosixPath
from gplatform_android_toolchain import ToolchainError, load_lock, resolve_toolchain

SCHEMA = "gplatform.android-export.v1"
ABIS = {"arm64-v8a", "armeabi-v7a", "x86", "x86_64"}
ROLES = {"runtime": 6, "renderer": 5, "audio": 7, "platform": 2}
DIGEST = re.compile(r"^[0-9a-f]{64}$")
PACKAGE = re.compile(r"^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$")

class ExportError(RuntimeError): pass

def require(ok, message):
    if not ok: raise ExportError(message)

def relative(value, label):
    require(isinstance(value, str) and value.strip(), f"{label} must be a non-empty relative path")
    p = PurePosixPath(value.replace("\\", "/"))
    require(not p.is_absolute() and all(x not in ("", ".", "..") for x in p.parts), f"unsafe relative path: {label}")
    require("\x00" not in value, f"NUL in path: {label}")
    return p

def directory(base, value, label):
    p = (base.resolve(strict=True) / Path(*relative(value, label).parts)).resolve(strict=True)
    require(p.is_dir() and base.resolve() in p.parents, f"{label} must be a directory inside the manifest root")
    return p

def file_at(root, record, label):
    require(isinstance(record, dict), f"{label} must be an object")
    p = (root.resolve(strict=True) / Path(*relative(record.get("path", ""), label + ".path").parts)).resolve(strict=True)
    require(root.resolve() in p.parents and p.is_file(), f"{label} escapes its root or is not a file")
    digest = record.get("sha256")
    require(isinstance(digest, str) and DIGEST.fullmatch(digest), f"{label}.sha256 must be lowercase SHA-256")
    h = hashlib.sha256()
    with p.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""): h.update(block)
    require(h.hexdigest() == digest, f"SHA-256 mismatch: {label}")
    if "sizeBytes" in record: require(record["sizeBytes"] == p.stat().st_size, f"sizeBytes mismatch: {label}")
    return p

def validate(m, path):
    require(isinstance(m, dict) and m.get("schema") == SCHEMA, f"manifest schema must be {SCHEMA}")
    require(isinstance(m.get("exportId"), str) and m["exportId"], "exportId is required")
    for key in ("project", "game", "runtime", "renderer", "android", "build", "roots", "assets", "nativeLibraries", "shaderArtifacts", "integration"):
        require(isinstance(m.get(key), dict if key != "shaderArtifacts" else list), f"{key} has an invalid type")
    for key in ("id", "name", "version"): require(bool(m["project"].get(key)), f"project.{key} is required")
    require(bool(m["game"].get("entrySceneId")), "game.entrySceneId is required")
    require(bool(m["runtime"].get("apiVersion")), "runtime.apiVersion is required")
    renderer = m["renderer"].get("backend")
    require(renderer in ("vulkan", "opengles"), "renderer.backend must be vulkan or opengles")
    android = m["android"]
    require(PACKAGE.fullmatch(str(android.get("applicationId", ""))) is not None, "android.applicationId is invalid")
    abis = android.get("abis")
    require(isinstance(abis, list) and abis and all(isinstance(x, str) for x in abis) and len(abis) == len(set(abis)) and set(abis) <= ABIS, "android.abis is invalid")
    require(isinstance(m["renderer"].get("requiredCapabilities"), list) and all(isinstance(x, str) for x in m["renderer"]["requiredCapabilities"]), "renderer.requiredCapabilities must be a string array")
    require(isinstance(android.get("permissions", []), list) and isinstance(android.get("features", []), list), "Android permissions/features must be arrays")
    sdk = android.get("sdkPolicy", {})
    require(all(isinstance(sdk.get(k), int) and sdk[k] > 0 for k in ("minSdk", "targetSdk", "compileSdk")), "SDK policy is incomplete")
    require(sdk["minSdk"] <= sdk["targetSdk"] <= sdk["compileSdk"], "SDK policy order is invalid")
    tool = android.get("toolchain", {})
    require(all(isinstance(tool.get(k), str) and tool[k] for k in ("jdk", "gradle", "agp", "ndk", "cmake")), "toolchain lock is incomplete")
    locked = load_lock()
    for key, expected in (("jdk", locked["jdk"]["version"]), ("gradle", locked["gradle"]["version"]), ("agp", locked["agp"]["version"]), ("ndk", locked["ndk"]["version"]), ("cmake", locked["cmake"]["version"])):
        require(tool[key] == expected, f"android.toolchain.{key} must match the repository toolchain lock ({expected})")
    for key in ("minSdk", "targetSdk", "compileSdk"):
        require(sdk[key] == locked["sdk"][key], f"android.sdkPolicy.{key} must match the repository toolchain lock ({locked['sdk'][key]})")
    require(m["build"].get("variant") in ("debug", "profile", "release"), "build.variant is invalid")
    require(m["build"].get("signingPolicy") in ("debug", "external", "unsigned"), "build.signingPolicy is invalid")
    if m["build"]["variant"] == "debug": require(m["build"]["signingPolicy"] == "debug", "debug variant must use debug signing policy")
    if m["build"]["variant"] == "release": require(m["build"]["signingPolicy"] in ("external", "unsigned"), "release variant must use external or unsigned signing policy")
    for permission in android.get("permissions", []):
        require(isinstance(permission, str) and re.fullmatch(r"[A-Za-z0-9_.]+", permission), "invalid Android permission")
    for feature in android.get("features", []):
        require(isinstance(feature, dict) and isinstance(feature.get("name"), str) and bool(feature["name"]) and isinstance(feature.get("required"), bool), "invalid Android feature")
    roots = m["roots"]
    assets = directory(path.parent, roots.get("assets", ""), "roots.assets")
    native = directory(path.parent, roots.get("nativeArtifacts", ""), "roots.nativeArtifacts")
    shaders = directory(path.parent, roots.get("shaderArtifacts", ""), "roots.shaderArtifacts")
    records = m["assets"].get("dependencies")
    closure = m["assets"].get("dependencyClosureSha256")
    require(isinstance(records, list) and isinstance(closure, str) and DIGEST.fullmatch(closure), "asset dependency closure is incomplete")
    ids, canonical, asset_paths = set(), [], set()
    for i, item in enumerate(records):
        require(isinstance(item, dict) and isinstance(item.get("assetId"), str) and item["assetId"] and item["assetId"] not in ids, f"duplicate/missing asset ID at dependency {i}")
        require(isinstance(item.get("sizeBytes"), int) and item["sizeBytes"] >= 0, f"asset {item['assetId']} has invalid sizeBytes")
        ids.add(item["assetId"]); file_at(assets, item, f"assets.dependencies[{i}]")
        normalized_path = PurePosixPath(item["path"]).as_posix().casefold()
        require(normalized_path not in asset_paths, f"duplicate/case-colliding asset path: {item['path']}")
        asset_paths.add(normalized_path)
        deps = item.get("dependencies", [])
        require(isinstance(deps, list) and all(isinstance(x, str) for x in deps) and len(deps) == len(set(deps)), "asset dependencies must be unique string IDs")
        canonical.append("\0".join((item["assetId"], item["path"], str(item["sizeBytes"]), item["sha256"], ",".join(sorted(deps)))))
    for item in records: require(set(item.get("dependencies", [])) <= ids, f"unresolved dependency in {item['assetId']}")
    actual = hashlib.sha256("\n".join(sorted(canonical)).encode()).hexdigest()
    require(actual == closure, "dependencyClosureSha256 does not match the canonical dependency closure")
    content_documents = m.get("contentDocuments")
    require(isinstance(content_documents, list) and content_documents, "contentDocuments must include the packaged project, scenes and timelines")
    document_ids, document_paths, document_types = set(), set(), set()
    for document in content_documents:
        require(isinstance(document, dict) and document.get("type") in ("project", "scene", "timeline"), "invalid project content document")
        doc_id = document.get("documentId")
        require(isinstance(doc_id, str) and doc_id and doc_id not in document_ids, "content document ID is missing or duplicated")
        document_ids.add(doc_id)
        p = file_at(assets, document, "content document")
        require(isinstance(document.get("sizeBytes"), int) and document["sizeBytes"] == p.stat().st_size, "content document sizeBytes mismatch")
        normalized = document["path"].casefold()
        require(normalized not in document_paths, "duplicate/case-colliding project content path")
        document_paths.add(normalized)
        doc_path = PurePosixPath(document["path"])
        if document["type"] == "project": require(doc_path.as_posix().casefold() == "project.gproj", "project content document must be Project.gproj")
        if document["type"] == "scene": require(doc_path.parts[0].casefold() == "scenes" and doc_path.suffix.casefold() == ".gscene", "scene content documents must be .gscene files under Scenes/")
        if document["type"] == "timeline": require(doc_path.parts[0].casefold() == "timelines" and doc_path.suffix.casefold() == ".gtimeline", "timeline content documents must be .gtimeline files under Timelines/")
        document_types.add(document["type"])
    require({"project", "scene", "timeline"} <= document_types, "contentDocuments must include Project.gproj, scene documents and timeline documents")
    native_map = m["nativeLibraries"]
    require(set(native_map) == set(abis), "nativeLibraries ABI keys must exactly match android.abis")
    for abi, libs in native_map.items():
        require(isinstance(libs, list) and libs, f"no native libraries for {abi}")
        names, cmake_targets, artifact_ids = set(), set(), set()
        for lib in libs:
            require(isinstance(lib, dict), f"nativeLibraries.{abi} entries must be objects")
            p = file_at(native, lib, f"nativeLibraries.{abi}")
            artifact_id, name, role = lib.get("artifactId"), lib.get("name"), lib.get("role")
            require(isinstance(artifact_id, str) and re.fullmatch(r"[A-Za-z0-9_.-]+", artifact_id) and artifact_id.casefold() not in artifact_ids, f"native library artifactId is invalid or duplicated for {abi}")
            artifact_ids.add(artifact_id.casefold())
            require(isinstance(name, str) and re.fullmatch(r"lib[A-Za-z0-9_.+-]+\.so", name) and p.name == name, "invalid native library name")
            require(name.casefold() not in names, f"duplicate/case-colliding native library {name} for {abi}"); names.add(name.casefold())
            target_name = re.sub(r"[^A-Za-z0-9_]", "_", name[:-3])
            require(target_name not in cmake_targets, f"native library names collide as CMake targets for {abi}: {name}")
            cmake_targets.add(target_name)
            require(isinstance(role, str) and role in ROLES and lib.get("ownerLevel") == ROLES[role], f"native library {name} has incorrect ownerLevel for role {role}")
    shader_ids = set()
    for shader in m["shaderArtifacts"]:
        require(isinstance(shader, dict), "shader artifact entries must be objects")
        shader_id = shader.get("id")
        require(isinstance(shader_id, str) and re.fullmatch(r"[A-Za-z0-9_.-]+", shader_id) and shader_id not in (".", "..") and shader_id.casefold() not in shader_ids, "shader artifact ID is unsafe or duplicated")
        shader_ids.add(shader_id.casefold())
        require(shader.get("backend") == renderer, "shader backend does not match selected renderer")
        for key in ("id", "target", "sourceHash", "compiler", "compilerVersion"): require(bool(shader.get(key)), f"shader artifact missing {key}")
        require(isinstance(shader.get("sourceHash"), str) and DIGEST.fullmatch(shader["sourceHash"]), "shader sourceHash must be lowercase SHA-256")
        file_at(shaders, shader, "shader artifact")
    integration = m["integration"]
    for level in ("level2", "level5", "level6", "level7", "level10"): require(isinstance(integration.get(level), dict), f"integration.{level} is required")
    require(integration["level5"].get("rendererBackend") == renderer, "Level 5 renderer identity mismatch")
    require(integration["level6"].get("runtimeApiVersion") == m["runtime"]["apiVersion"], "Level 6 runtime API mismatch")
    require(bool(integration["level2"].get("exporterVersion")) and bool(integration["level6"].get("hostContractVersion")) and bool(integration["level10"].get("requestId")), "integration version/request identity missing")
    for level, key in (("level5", "rendererArtifactIds"), ("level6", "runtimeArtifactIds"), ("level7", "audioArtifactIds")):
        values = integration[level].get(key)
        require(isinstance(values, list) and all(isinstance(x, str) for x in values) and len({x.casefold() for x in values}) == len(values), f"integration.{level}.{key} must be a unique string array")
    declared_role_ids = {"renderer": {x.casefold() for x in integration["level5"]["rendererArtifactIds"]}, "runtime": {x.casefold() for x in integration["level6"]["runtimeArtifactIds"]}, "audio": {x.casefold() for x in integration["level7"]["audioArtifactIds"]}}
    for abi, libs in native_map.items():
        for role, expected_ids in declared_role_ids.items():
            actual_ids = {lib["artifactId"].casefold() for lib in libs if lib["role"] == role}
            require(actual_ids == expected_ids, f"{abi} {role} artifact IDs do not match the Level {ROLES[role]} integration contract")
    return assets, native, shaders

def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8", newline="\n")

def studio_executable(project_dir=None):
    report = resolve_toolchain(project_dir=project_dir)
    component = next((item for item in report["components"] if item["name"] == "android-studio"), None)
    if not component or component["status"] != "compatible" or not component["resolvedPath"]:
        return None
    return Path(component["resolvedPath"]).resolve()

def _version(command, pattern):
    try:
        p = subprocess.run(command, capture_output=True, text=True, timeout=15)
        match = re.search(pattern, p.stdout + "\n" + p.stderr) if p.returncode == 0 else None
        return match.group(1) if match else None
    except (OSError, subprocess.TimeoutExpired): return None

def toolchain_report(m, project_dir=None):
    report = resolve_toolchain(project_dir=project_dir)
    report["manifestToolchain"] = m["android"]["toolchain"]
    report["manifestSdkPolicy"] = m["android"]["sdkPolicy"]
    return report

def _wrapper_jar_is_valid(path, expected_sha256):
    candidate = Path(path)
    if not candidate.is_file() or candidate.stat().st_size == 0:
        return False
    digest = hashlib.sha256(candidate.read_bytes()).hexdigest()
    if digest != expected_sha256 or not zipfile.is_zipfile(candidate):
        return False
    try:
        with zipfile.ZipFile(candidate) as archive:
            return "org/gradle/wrapper/GradleWrapperMain.class" in archive.namelist() and archive.testzip() is None
    except (OSError, zipfile.BadZipFile):
        return False


def _wrapper_cache_path(version):
    if os.name == "nt":
        root = Path(os.environ.get("LOCALAPPDATA", Path.home() / "AppData/Local"))
    else:
        root = Path(os.environ.get("XDG_CACHE_HOME", Path.home() / ".cache"))
    return root / "GPlatform" / "GradleWrapper" / version / "gradle-wrapper.jar"


def _install_gradle_wrapper(stage, template_root, lock=None):
    lock = lock or load_lock()
    gradle = lock["gradle"]
    version = gradle["version"]
    expected_jar = gradle["wrapperJarSha256"]
    expected_distribution = gradle["distributionSha256Sum"]
    wrapper_dir = Path(stage) / "gradle/wrapper"
    wrapper_dir.mkdir(parents=True, exist_ok=True)
    template_wrapper = Path(template_root) / "gradle/wrapper"
    for name in ("gradlew", "gradlew.bat"):
        source = Path(template_root) / name
        require(source.is_file(), f"Gradle Wrapper launcher template is missing: {source}")
        shutil.copy2(source, Path(stage) / name)
    properties_source = template_wrapper / "gradle-wrapper.properties"
    require(properties_source.is_file(), "Gradle Wrapper properties template is missing.")
    properties = properties_source.read_text(encoding="utf-8")
    expected_url = f"https\\://services.gradle.org/distributions/gradle-{version}-{gradle['distribution']}.zip"
    require(f"distributionUrl={expected_url}" in properties, "Gradle Wrapper template distributionUrl differs from the toolchain lock.")
    require(f"distributionSha256Sum={expected_distribution}" in properties, "Gradle Wrapper template distribution checksum differs from the toolchain lock.")
    (wrapper_dir / "gradle-wrapper.properties").write_text(properties, encoding="utf-8", newline="\n")

    cache_file = _wrapper_cache_path(version)
    if not _wrapper_jar_is_valid(cache_file, expected_jar):
        cache_file.parent.mkdir(parents=True, exist_ok=True)
        url = gradle["wrapperJarUrl"]
        require(url == f"https://services.gradle.org/distributions/gradle-{version}-wrapper.jar",
                "Gradle Wrapper JAR URL must use the official pinned Gradle distribution endpoint.")
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "GPlatform-Android-Exporter/1.0"})
            with urllib.request.urlopen(request, timeout=30) as response:
                payload = response.read(2 * 1024 * 1024 + 1)
        except (OSError, TimeoutError) as exc:
            raise ExportError(f"Cannot obtain the official Gradle {version} Wrapper JAR. Check network access to services.gradle.org or restore the verified cache: {exc}") from exc
        require(0 < len(payload) <= 2 * 1024 * 1024, "Downloaded Gradle Wrapper JAR has an invalid size.")
        actual = hashlib.sha256(payload).hexdigest()
        require(actual == expected_jar, f"Gradle Wrapper JAR SHA-256 mismatch: expected {expected_jar}, received {actual}.")
        with tempfile.NamedTemporaryFile(prefix="gradle-wrapper-", suffix=".jar.tmp", dir=cache_file.parent, delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(payload)
        try:
            require(_wrapper_jar_is_valid(temporary, expected_jar), "Downloaded Gradle Wrapper JAR is not a valid official wrapper archive.")
            temporary.replace(cache_file)
        finally:
            temporary.unlink(missing_ok=True)
    destination = wrapper_dir / "gradle-wrapper.jar"
    shutil.copy2(cache_file, destination)
    if os.name != "nt":
        launcher = Path(stage) / "gradlew"
        launcher.chmod(launcher.stat().st_mode | 0o111)
    require(_wrapper_jar_is_valid(destination, expected_jar), "Staged Gradle Wrapper JAR failed final integrity validation.")
    return {"version": version, "jarSha256": expected_jar, "distributionSha256": expected_distribution}


def generate(manifest_path, output):
    manifest_path = Path(manifest_path).resolve(strict=True)
    m = json.loads(manifest_path.read_text(encoding="utf-8"))
    assets, native, shaders = validate(m, manifest_path)
    output = Path(output).resolve()
    require(not output.exists() or (output.is_dir() and not any(output.iterdir())), f"output must not exist or must be empty: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    stage = Path(tempfile.mkdtemp(prefix=f".{output.name}.stage-", dir=output.parent))
    try:
        app, package = stage / "app", m["android"]["applicationId"]
        java_dir = app / "src/main/java" / package.replace(".", "/"); cpp = app / "src/main/cpp"
        java_dir.mkdir(parents=True); cpp.mkdir(parents=True)
        repository_root = Path(__file__).resolve().parents[7]
        template_root = repository_root / "Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Templates/AndroidApplicationTemplate"
        asset_provider_root = repository_root / "Levels/Level_2_Project_Asset_Content_Management/AssetCooking/Platforms/Android/Exporter/native"
        asset_provider_header = asset_provider_root / "include/GPlatform/Android/AndroidAssetProvider.h"
        asset_provider_source = asset_provider_root / "AndroidAssetProvider.cpp"
        require(asset_provider_header.is_file() and asset_provider_source.is_file(),
                "Level 2 Android AssetManager provider source/header are missing from the repository.")
        native_include = cpp / "include/GPlatform/Android"
        native_include.mkdir(parents=True, exist_ok=True)
        shutil.copy2(asset_provider_header, native_include / asset_provider_header.name)
        shutil.copy2(asset_provider_source, cpp / asset_provider_source.name)
        abis = ", ".join(json.dumps(x) for x in m["android"]["abis"])
        write(stage / "settings.gradle.kts", 'pluginManagement { repositories { google(); mavenCentral(); gradlePluginPortal() } }\ndependencyResolutionManagement { repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS); repositories { google(); mavenCentral() } }\nrootProject.name = "GPlatformExport"\ninclude(":app")\n')
        write(stage / "build.gradle.kts", f'plugins {{ id("com.android.application") version "{m["android"]["toolchain"]["agp"]}" apply false }}\n')
        write(stage / "gradle.properties", "org.gradle.jvmargs=-Xmx3g -Dfile.encoding=UTF-8\norg.gradle.parallel=true\norg.gradle.caching=true\nandroid.useAndroidX=true\nandroid.nonTransitiveRClass=true\nandroid.prefabVersion=2.0.0\n")
        sdk = m["android"]["sdkPolicy"]; tool = m["android"]["toolchain"]
        signing_block = ""
        if m["build"]["signingPolicy"] == "external":
            signing_block = '''\nsigningConfigs {\n create("gplatformExternal") {\n  storeFile = file(System.getenv("GPLATFORM_ANDROID_KEYSTORE") ?: "UNCONFIGURED_GPLATFORM_ANDROID_KEYSTORE")\n  storePassword = System.getenv("GPLATFORM_ANDROID_KEYSTORE_PASSWORD") ?: ""\n  keyAlias = System.getenv("GPLATFORM_ANDROID_KEY_ALIAS") ?: ""\n  keyPassword = System.getenv("GPLATFORM_ANDROID_KEY_PASSWORD") ?: ""\n }\n}\n'''
        release_signing = 'signingConfig = signingConfigs.getByName("gplatformExternal")' if m["build"]["signingPolicy"] == "external" else "signingConfig = null" if m["build"]["signingPolicy"] == "unsigned" else ""
        profile_signing = 'signingConfig = signingConfigs.getByName("debug")' if m["build"]["signingPolicy"] == "debug" else release_signing
        locked_activity = load_lock()["gameActivity"]
        write(app / "build.gradle.kts", f'''plugins {{ id("com.android.application") }}
android {{
 namespace = "{package}"
 compileSdk = {sdk["compileSdk"]}
 buildToolsVersion = "{load_lock()["sdk"]["buildTools"]}"
 defaultConfig {{
  applicationId = "{package}"
  minSdk = {sdk["minSdk"]}
  targetSdk = {sdk["targetSdk"]}
  ndkVersion = "{tool["ndk"]}"
  ndk {{ abiFilters += listOf({abis}) }}
  externalNativeBuild {{ cmake {{ cppFlags += "-std=c++20" }} }}
 }}
 buildFeatures {{ prefab = true }}
 {signing_block}
 externalNativeBuild {{ cmake {{ path = file("src/main/cpp/CMakeLists.txt"); version = "{tool["cmake"]}" }} }}
 buildTypes {{
  getByName("debug") {{ isDebuggable = true }}
  getByName("release") {{ isMinifyEnabled = false; {release_signing} }}
  create("profile") {{ initWith(getByName("release")); isDebuggable = true; matchingFallbacks += listOf("debug", "release"); {profile_signing} }}
 }}
}}
dependencies {{ implementation("{locked_activity["group"]}:{locked_activity["artifact"]}:{locked_activity["version"]}") }}
''')
        perms = "\n".join(f' <uses-permission android:name="{html.escape(x, quote=True)}" />' for x in m["android"].get("permissions", []))
        feats = "\n".join(f' <uses-feature android:name="{html.escape(x["name"], quote=True)}" android:required="{str(x["required"]).lower()}" />' for x in m["android"].get("features", []))
        write(app / "src/main/AndroidManifest.xml", f'''<manifest xmlns:android="http://schemas.android.com/apk/res/android">
{perms}
{feats}
 <application android:allowBackup="false" android:hasCode="true" android:label="{html.escape(m["project"]["name"], quote=True)}">
  <activity android:name=".GPlatformGameActivity" android:exported="true" android:configChanges="orientation|keyboardHidden|screenSize|smallestScreenSize|uiMode">
   <meta-data android:name="android.app.lib_name" android:value="gplatform_android_game" />
   <intent-filter><action android:name="android.intent.action.MAIN"/><category android:name="android.intent.category.LAUNCHER"/></intent-filter>
  </activity>
 </application>
</manifest>
''')
        write(java_dir / "GPlatformGameActivity.java", f'''package {package};
import com.google.androidgamesdk.GameActivity;
public final class GPlatformGameActivity extends GameActivity {{
 static {{ System.loadLibrary("gplatform_android_game"); }}
}}
''')
        write(cpp / "GameActivityHost.cpp", '''#include <game-activity/native_app_glue/android_native_app_glue.h>
#include <GPlatform/Android/AndroidAssetProvider.h>
#include <android/choreographer.h>
#include <android/log.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <cstdint>
#include <string>

namespace {
constexpr char kLogTag[] = "GPlatformAndroidHost";
using RendererVersion = uint32_t (*)();
using AudioVersion = uint32_t (*)();
using AudioCreate = void* (*)();
using AudioDestroy = void (*)(void*);
using AudioAction = int32_t (*)(void*);
using AudioFocus = int32_t (*)(void*, int32_t);
using RendererCreate = void* (*)();
using RendererDestroy = void (*)(void*);
using RendererAttach = int32_t (*)(void*, ANativeWindow*, int32_t);
using RendererDetach = void (*)(void*);
using RendererResize = int32_t (*)(void*, ANativeWindow*);
using RendererPresent = int32_t (*)(void*, float, float, float, float);
using RendererError = const char* (*)(void*);
struct HostState final {
 android_app* app{};
 AChoreographer* choreographer{};
 void* rendererLibrary{};
 void* renderer{};
 void* audioLibrary{};
 void* audio{};
 AudioDestroy destroyAudio{};
 AudioAction startAudio{};
 AudioAction pauseAudio{};
 AudioAction resumeAudio{};
 AudioAction stopAudio{};
 AudioFocus setAudioFocus{};
 RendererDestroy destroyRenderer{};
 RendererAttach attachWindow{};
 RendererDetach detachWindow{};
 RendererResize resizeRenderer{};
 RendererPresent presentClear{};
 RendererError lastError{};
 bool resumed{false};
 bool surfaceAvailable{false};
 bool framePosted{false};
 std::uint64_t surfaceGeneration{0};
 GpAndroidAssetStore assetStore{};
};
void post_frame(HostState* state);
void on_frame(long frameTimeNanos, void* context) {
 auto* state = static_cast<HostState*>(context);
 if (!state) return;
 state->framePosted = false;
 if (!state->app || state->app->destroyRequested || !state->resumed ||
     !state->surfaceAvailable || !state->renderer || !state->presentClear) return;
 if (!state->presentClear(state->renderer, 0.025f, 0.035f, 0.055f, 1.0f)) {
  const std::string error = state->lastError ? state->lastError(state->renderer) : "renderer present failed";
  if (state->resizeRenderer && state->app->window &&
      state->resizeRenderer(state->renderer, state->app->window)) {
   __android_log_print(ANDROID_LOG_WARN, kLogTag, "Renderer surface recreated after presentation failure: %s", error.c_str());
   post_frame(state);
   return;
  }
  __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Renderer presentation stopped: %s", error.c_str());
  return;
 }
 post_frame(state);
}
void post_frame(HostState* state) {
 if (!state || state->framePosted || !state->resumed || !state->surfaceAvailable ||
     !state->renderer || !state->choreographer) return;
 state->framePosted = true;
 AChoreographer_postFrameCallback(state->choreographer, on_frame, state);
}
void on_app_command(android_app* app, std::int32_t command) {
 auto* state = static_cast<HostState*>(app->userData);
 if (!state) return;
 switch (command) {
 case APP_CMD_RESUME:
  state->resumed = true;
  if (state->audio && state->startAudio && state->startAudio(state->audio) && state->resumeAudio)
   (void)state->resumeAudio(state->audio);
  post_frame(state);
  break;
 case APP_CMD_PAUSE:
 case APP_CMD_STOP:
  state->resumed = false;
  if (state->audio && state->pauseAudio) (void)state->pauseAudio(state->audio);
  break;
 case APP_CMD_INIT_WINDOW:
  if (state->surfaceAvailable) break;
  if (state->surfaceGeneration != UINT64_MAX) ++state->surfaceGeneration;
  if (app->window && state->renderer && state->attachWindow) {
   state->surfaceAvailable = state->attachWindow(state->renderer, app->window, 1) != 0;
   if (!state->surfaceAvailable) {
    const char* error = state->lastError ? state->lastError(state->renderer) : "renderer attach failed";
    __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Native window attach failed: %s", error ? error : "unknown error");
   } else post_frame(state);
  }
  break;
 case APP_CMD_TERM_WINDOW:
  state->surfaceAvailable = false;
  if (state->renderer && state->detachWindow) state->detachWindow(state->renderer);
  break;
 case APP_CMD_GAINED_FOCUS:
  if (state->audio && state->setAudioFocus) (void)state->setAudioFocus(state->audio, 1);
  break;
 case APP_CMD_LOST_FOCUS:
  if (state->audio && state->setAudioFocus) (void)state->setAudioFocus(state->audio, 0);
  break;
 default:
  break;
 }
}
} // namespace

extern "C" void android_main(android_app* app) {
 if (!app) return;
 app_dummy();
 HostState state{};
 state.app = app;
 state.choreographer = AChoreographer_getInstance();
 state.assetStore = gplatform_android_asset_store_create(app->activity ? app->activity->assetManager : nullptr);
 if (state.assetStore) {
  GpAndroidAsset manifest = gplatform_android_asset_open(state.assetStore, "gplatform-runtime-manifest.json");
  if (manifest) {
   const auto manifestBytes = gplatform_android_asset_size(manifest);
   __android_log_print(ANDROID_LOG_INFO, kLogTag, "Packaged Level 2 runtime manifest opened (%lld bytes).", static_cast<long long>(manifestBytes));
   gplatform_android_asset_close(manifest);
  } else __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Packaged Level 2 runtime manifest is missing.");
 } else __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Android AssetManager is unavailable.");
 state.rendererLibrary = dlopen("libgplatform_renderer.so", RTLD_NOW | RTLD_LOCAL);
 state.audioLibrary = dlopen("libgplatform_audio.so", RTLD_NOW | RTLD_LOCAL);
 if (state.rendererLibrary) {
  auto version = reinterpret_cast<RendererVersion>(dlsym(state.rendererLibrary, "gplatform_android_renderer_abi_version"));
  auto create = reinterpret_cast<RendererCreate>(dlsym(state.rendererLibrary, "gplatform_android_renderer_create"));
  state.destroyRenderer = reinterpret_cast<RendererDestroy>(dlsym(state.rendererLibrary, "gplatform_android_renderer_destroy"));
  state.attachWindow = reinterpret_cast<RendererAttach>(dlsym(state.rendererLibrary, "gplatform_android_renderer_attach_window"));
  state.detachWindow = reinterpret_cast<RendererDetach>(dlsym(state.rendererLibrary, "gplatform_android_renderer_detach_window"));
  state.resizeRenderer = reinterpret_cast<RendererResize>(dlsym(state.rendererLibrary, "gplatform_android_renderer_resize"));
  state.presentClear = reinterpret_cast<RendererPresent>(dlsym(state.rendererLibrary, "gplatform_android_renderer_present_clear"));
  state.lastError = reinterpret_cast<RendererError>(dlsym(state.rendererLibrary, "gplatform_android_renderer_last_error"));
  if (version && version() == 1 && create && state.destroyRenderer && state.attachWindow && state.detachWindow && state.resizeRenderer && state.presentClear)
   state.renderer = create();
 }
 if (state.audioLibrary) {
  auto version = reinterpret_cast<AudioVersion>(dlsym(state.audioLibrary, "gplatform_android_audio_abi_version"));
  auto create = reinterpret_cast<AudioCreate>(dlsym(state.audioLibrary, "gplatform_android_audio_create"));
  state.destroyAudio = reinterpret_cast<AudioDestroy>(dlsym(state.audioLibrary, "gplatform_android_audio_destroy"));
  state.startAudio = reinterpret_cast<AudioAction>(dlsym(state.audioLibrary, "gplatform_android_audio_start"));
  state.pauseAudio = reinterpret_cast<AudioAction>(dlsym(state.audioLibrary, "gplatform_android_audio_pause"));
  state.resumeAudio = reinterpret_cast<AudioAction>(dlsym(state.audioLibrary, "gplatform_android_audio_resume"));
  state.stopAudio = reinterpret_cast<AudioAction>(dlsym(state.audioLibrary, "gplatform_android_audio_stop"));
  state.setAudioFocus = reinterpret_cast<AudioFocus>(dlsym(state.audioLibrary, "gplatform_android_audio_set_focus"));
  if (version && version() == 1 && create && state.destroyAudio && state.startAudio && state.pauseAudio && state.resumeAudio && state.stopAudio && state.setAudioFocus)
   state.audio = create();
 }
 app->userData = &state;
 app->onAppCmd = on_app_command;
 android_app_set_key_event_filter(app, nullptr);
 android_app_set_motion_event_filter(app, nullptr);
 if (!state.renderer)
  __android_log_print(ANDROID_LOG_ERROR, kLogTag, "Level 5 renderer artifact/libgplatform_renderer.so is missing or does not expose the required ABI.");
 if (!state.audio)
  __android_log_print(ANDROID_LOG_WARN, kLogTag, "Level 7 audio artifact/libgplatform_audio.so is missing or does not expose the required ABI.");
 while (app->destroyRequested == 0) {
  int events = 0;
  android_poll_source* source = nullptr;
  const int result = ALooper_pollOnce(-1, nullptr, &events, reinterpret_cast<void**>(&source));
  if (result >= 0 && source) source->process(app, source);
 }
 state.resumed = false;
 state.surfaceAvailable = false;
 if (state.renderer && state.destroyRenderer) state.destroyRenderer(state.renderer);
 if (state.rendererLibrary) dlclose(state.rendererLibrary);
 if (state.audio && state.stopAudio) (void)state.stopAudio(state.audio);
 if (state.audio && state.destroyAudio) state.destroyAudio(state.audio);
 if (state.audioLibrary) dlclose(state.audioLibrary);
 if (state.assetStore) gplatform_android_asset_store_destroy(state.assetStore);
 app->onAppCmd = nullptr;
 app->userData = nullptr;
}
''')
        cmake = ['cmake_minimum_required(VERSION 3.22.1)', 'project(GPlatformExport LANGUAGES C CXX)', 'if(NOT ANDROID)', ' message(FATAL_ERROR "Use the Android NDK CMake toolchain")', 'endif()', 'find_package(game-activity REQUIRED CONFIG)', 'add_library(gplatform_android_game SHARED GameActivityHost.cpp AndroidAssetProvider.cpp)', 'target_compile_features(gplatform_android_game PRIVATE cxx_std_20)', 'target_include_directories(gplatform_android_game PRIVATE include)', 'target_link_options(gplatform_android_game PRIVATE "-Wl,-z,max-page-size=16384")', 'target_link_libraries(gplatform_android_game PRIVATE game-activity::game-activity_static android log dl)']
        for abi, libs in m["nativeLibraries"].items():
            for lib in libs:
                target = re.sub(r"[^A-Za-z0-9_]", "_", lib["name"][:-3])
                cmake += [f'if(ANDROID_ABI STREQUAL "{abi}")', f' add_library({target} SHARED IMPORTED GLOBAL)', f' set_target_properties({target} PROPERTIES IMPORTED_LOCATION "$' + '{CMAKE_CURRENT_LIST_DIR}/../jniLibs/' + f'{abi}/{lib["name"]}")', f' target_link_libraries(gplatform_android_game PRIVATE {target})', 'endif()']
        write(cpp / "CMakeLists.txt", "\n".join(cmake) + "\n")
        asset_dir = app / "src/main/assets/gplatform"
        for item in m["assets"]["dependencies"]:
            src = file_at(assets, item, "asset"); dst = asset_dir / "assets" / Path(*relative(item["path"], "asset.path").parts)
            dst.parent.mkdir(parents=True, exist_ok=True); shutil.copy2(src, dst)
        for document in m["contentDocuments"]:
            src = file_at(assets, document, "content document"); dst = asset_dir / "project" / Path(*relative(document["path"], "contentDocument.path").parts)
            dst.parent.mkdir(parents=True, exist_ok=True); shutil.copy2(src, dst)
        for abi, libs in m["nativeLibraries"].items():
            for lib in libs:
                dst = app / "src/main/jniLibs" / abi / lib["name"]; dst.parent.mkdir(parents=True, exist_ok=True); shutil.copy2(file_at(native, lib, "native library"), dst)
        shader_manifest = []
        for shader in m["shaderArtifacts"]:
            src = file_at(shaders, shader, "shader"); dst = asset_dir / "shaders" / (shader["id"] + src.suffix)
            dst.parent.mkdir(parents=True, exist_ok=True); shutil.copy2(src, dst)
            shader_manifest.append({k: shader[k] for k in ("id", "backend", "target", "sourceHash", "compiler", "compilerVersion", "sha256")} | {"path": "shaders/" + dst.name})
        runtime_assets = [dict(item, packagedPath="assets/" + item["path"]) for item in m["assets"]["dependencies"]]
        runtime_documents = [dict(item, packagedPath="project/" + item["path"]) for item in m["contentDocuments"]]
        runtime_native = {abi: [dict(lib, packagedPath="jniLibs/" + abi + "/" + lib["name"]) for lib in libs] for abi, libs in m["nativeLibraries"].items()}
        runtime_manifest = {"schema": "gplatform.android-runtime-manifest.v1", "exportId": m["exportId"], "project": m["project"], "entrySceneId": m["game"]["entrySceneId"], "runtimeApiVersion": m["runtime"]["apiVersion"], "renderer": m["renderer"], "android": {"applicationId": package, "abis": m["android"]["abis"]}, "nativeLibraries": runtime_native, "assets": {"dependencyClosureSha256": m["assets"]["dependencyClosureSha256"], "dependencies": runtime_assets}, "contentDocuments": runtime_documents, "shaderArtifacts": shader_manifest, "integration": m["integration"]}
        write(asset_dir / "gplatform-runtime-manifest.json", json.dumps(runtime_manifest, indent=2, ensure_ascii=False))
        write(asset_dir / "gplatform-shader-manifest.json", json.dumps(shader_manifest, indent=2, ensure_ascii=False))
        write(stage / "gplatform-export-manifest.json", json.dumps(m, indent=2, ensure_ascii=False))
        wrapper_info = _install_gradle_wrapper(stage, template_root, load_lock())
        wrapper = "generated"
        wrapper_message = "Official Gradle Wrapper JAR downloaded or restored from the verified local cache, SHA-256 checked against the repository lock, and paired with the checked-in cross-platform launchers."
        missing_by_abi = {abi: [role for role in ("runtime", "renderer", "audio") if role not in {x.get("role") for x in libs}] for abi, libs in m["nativeLibraries"].items()}
        missing = [f"{abi}:{role}" for abi, roles in missing_by_abi.items() for role in roles]
        signing_policy = m["build"]["signingPolicy"]
        external_signing_ready = all(os.environ.get(key) for key in ("GPLATFORM_ANDROID_KEYSTORE", "GPLATFORM_ANDROID_KEYSTORE_PASSWORD", "GPLATFORM_ANDROID_KEY_ALIAS", "GPLATFORM_ANDROID_KEY_PASSWORD")) and Path(os.environ["GPLATFORM_ANDROID_KEYSTORE"]).is_file() if signing_policy == "external" else False
        signing_ready = signing_policy == "debug" or (signing_policy == "external" and external_signing_ready)
        signing_diagnostic = ("Gradle debug keystore is used; this is not a release signing identity." if signing_policy == "debug" else "External keystore and signing environment are configured." if external_signing_ready else "External keystore/password/alias environment variables and an existing keystore file are required." if signing_policy == "external" else "Unsigned policy intentionally leaves release outputs unsigned; signing must be completed separately.")
        report = {"schema": "gplatform.android-project-generation-report.v1", "status": "generated", "exportId": m["exportId"], "projectId": m["project"]["id"], "output": str(output), "abis": m["android"]["abis"], "rendererBackend": m["renderer"]["backend"], "buildVariant": m["build"]["variant"], "gradleTask": "assemble" + m["build"]["variant"].capitalize(), "signingPolicy": m["build"]["signingPolicy"], "signingReady": signing_ready, "signingDiagnostic": signing_diagnostic, "assetCount": len(m["assets"]["dependencies"]), "shaderCount": len(shader_manifest), "gradleWrapperStatus": wrapper, "gradleWrapperDiagnostic": wrapper_message, "gradleWrapperSource": "official-verified-artifact", "gradleWrapperJarSha256": wrapper_info["jarSha256"], "gradleDistributionSha256": wrapper_info["distributionSha256"], "toolchain": toolchain_report(m, stage), "integrationReady": not missing, "missingNativeIntegrationRoles": missing, "missingNativeIntegrationRolesByAbi": missing_by_abi, "playableRuntimeReady": False, "playableRuntimeDiagnostic": "Generation is not proof of Level 6 runtime composition with Level 5 rendering, Level 7 audio and the Level 2 asset provider."}
        write(stage / "gplatform-generation-report.json", json.dumps(report, indent=2, ensure_ascii=False))
        write(stage / ".gitignore", ".gradle/\nbuild/\n**/build/\nlocal.properties\n*.jks\n*.keystore\n.idea/\n")
        write(stage / "README-GPlatform-Export.md", "# Generated GPlatform Android project\n\nGradle is the build authority. Android Studio is optional. SDK/NDK/JDK/CMake and signing credentials remain external. For external signing, set GPLATFORM_ANDROID_KEYSTORE, GPLATFORM_ANDROID_KEYSTORE_PASSWORD, GPLATFORM_ANDROID_KEY_ALIAS and GPLATFORM_ANDROID_KEY_PASSWORD in the build environment. Never put these secrets in the export manifest or source control. A generated project is not evidence of a playable game.\n")
        if output.exists(): output.rmdir()
        stage.replace(output)
        return report
    except Exception:
        shutil.rmtree(stage, ignore_errors=True)
        raise

def main(argv=None):
    parser = argparse.ArgumentParser(description="Generate a standalone Android Gradle project from a GPlatform export manifest.")
    parser.add_argument("manifest", nargs="?", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--open-android-studio", action="store_true", help="Open generated project after generation; explicit user request only.")
    parser.add_argument("--open-existing", type=Path, help="Open an already generated project without regenerating it.")
    args = parser.parse_args(argv)
    try:
        require(sys.version_info >= (3, 10), "Python 3.10 or newer is required")
        if args.open_existing:
            require(args.manifest is None and args.output is None and not args.open_android_studio, "--open-existing cannot be combined with generation arguments")
            project = args.open_existing.resolve(strict=True)
            require(project.is_dir(), "--open-existing must identify a generated project directory")
            studio = studio_executable(project)
            require(studio is not None, "A compatible Android Studio version was not found. Install the locked minimum or inspect the toolchain report.")
            subprocess.Popen([str(studio), str(project)], shell=False, close_fds=True)
            print(json.dumps({"status": "opened", "project": str(project), "androidStudio": str(studio)}, indent=2))
            return 0
        require(args.manifest is not None and args.output is not None, "manifest and --output are required for generation")
        report = generate(args.manifest, args.output)
        if args.open_android_studio:
            candidates = studio_executable(args.output.resolve())
            require(candidates is not None, "A compatible Android Studio version was not found. Install the locked minimum or inspect gplatform-generation-report.json.")
            subprocess.Popen([str(candidates), str(args.output.resolve())], shell=False, close_fds=True)
            report["androidStudio"] = {"status": "launched", "executable": str(candidates)}
            write(args.output / "gplatform-generation-report.json", json.dumps(report, indent=2, ensure_ascii=False))
        print(json.dumps(report, indent=2, ensure_ascii=False)); return 0
    except (ExportError, ToolchainError, OSError, ValueError, json.JSONDecodeError) as exc:
        print(json.dumps({"schema": "gplatform.android-project-generation-report.v1", "status": "failed", "error": str(exc)}, ensure_ascii=False), file=sys.stderr)
        return 2

if __name__ == "__main__": raise SystemExit(main())
