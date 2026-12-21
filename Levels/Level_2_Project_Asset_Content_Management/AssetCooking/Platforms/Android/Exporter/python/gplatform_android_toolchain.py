#!/usr/bin/env python3
"""Read-only Android toolchain discovery and compatibility report for GPlatform."""
from __future__ import annotations
import argparse
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
import hashlib
import zipfile
from pathlib import Path
from gplatform_android_schema import validate_instance

LOCK_PATH = Path(__file__).resolve().parents[1] / "toolchain" / "android-toolchain.lock.json"


class ToolchainError(RuntimeError):
    pass


def load_lock(path=LOCK_PATH):
    data = json.loads(Path(path).read_text(encoding="utf-8"))
    validate_instance(data, "gplatform-android-toolchain-lock.v1.schema.json", "Android toolchain lock")
    if not isinstance(data, dict) or data.get("schema") != "gplatform.android-toolchain-lock.v1":
        raise ToolchainError("Unsupported Android toolchain lock schema")
    try:
        required = ("androidStudio", "sdk", "jdk", "gradle", "agp", "ndk", "cmake", "gameActivity", "admob", "repositories", "supportedHostPlatforms")
        if any(key not in data for key in required):
            raise ToolchainError("Android toolchain lock is missing required component definitions")
        jdk = data["jdk"]
        if jdk["runtime"]["vendorPolicy"] != "ADOPTIUM":
            raise ToolchainError("The Android build lock only approves the Adoptium JDK vendor")
        if (str(jdk["runtimeMajor"]) != str(jdk["version"])
                or jdk["runtime"]["featureVersion"] != jdk["runtimeMajor"]
                or jdk["javaCompiler"]["featureVersion"] != jdk["runtimeMajor"]
                or jdk["runtime"]["daemonJvmCriteriaRequired"] is not True):
            raise ToolchainError("JDK runtime, compiler and daemon criteria must match the single locked feature version")
        if _version_tuple(data["gradle"]["version"]) < _version_tuple(data["gradle"]["minimumForAgp"]):
            raise ToolchainError("Locked Gradle version is below the minimum required by the locked AGP")
        for checksum_key in ("distributionSha256Sum", "wrapperJarSha256"):
            if not re.fullmatch(r"[0-9a-f]{64}", data["gradle"][checksum_key]):
                raise ToolchainError(f"Gradle lock {checksum_key} must be a lowercase SHA-256 digest")
        expected_wrapper_url = f"https://services.gradle.org/distributions/gradle-{data['gradle']['version']}-wrapper.jar"
        if data["gradle"]["wrapperJarUrl"] != expected_wrapper_url:
            raise ToolchainError("Gradle Wrapper JAR must use the official version-pinned services.gradle.org URL")
        if not _within_version_range(data["agp"]["version"], data["androidStudio"]["agpCompatibility"]["minimum"], data["androidStudio"]["agpCompatibility"]["maximum"]):
            raise ToolchainError("Locked AGP is outside the declared Android Studio compatibility range")
        repositories = data["repositories"]
        if repositories["pluginManagement"] != ["google"]:
            raise ToolchainError("Android plugin repositories must be restricted to the locked Google Maven source")
        if repositories["dependencyResolutionManagement"] != ["google", "mavenCentral"]:
            raise ToolchainError("Android dependency repositories must match the locked Google Maven and Maven Central allowlist")
        if repositories.get("allowInsecureProtocol") is not False or repositories.get("allowMavenLocal") is not False:
            raise ToolchainError("Android Gradle repository policy must reject insecure protocols and Maven Local")
        sdk = data["sdk"]
        if not sdk["minSdk"] <= sdk["targetSdk"] <= sdk["compileSdk"]:
            raise ToolchainError("Locked Android SDK policy must satisfy minSdk <= targetSdk <= compileSdk")
        if not _within_version_range(data["androidStudio"]["recommendedVersion"], data["androidStudio"]["minimumVersion"], data["androidStudio"]["maximumVersion"]):
            raise ToolchainError("Recommended Android Studio version is outside the reviewed support range")
    except (KeyError, TypeError) as exc:
        raise ToolchainError(f"Malformed Android toolchain lock: {exc}") from exc
    return data


def _run_version(command, patterns, timeout=12):
    try:
        result = subprocess.run(command, capture_output=True, text=True, timeout=timeout, check=False)
        output = result.stdout + "\n" + result.stderr
        if result.returncode:
            return None
        for pattern in patterns:
            match = re.search(pattern, output, re.IGNORECASE | re.MULTILINE)
            if match:
                return match.group(1).strip()
    except (OSError, subprocess.TimeoutExpired):
        pass
    return None


def _version_tuple(value):
    if not isinstance(value, str):
        return ()
    match = re.search(r"(\d+(?:\.\d+){1,3})", value)
    return tuple(int(part) for part in match.group(1).split(".")) if match else ()



def _within_version_range(value, minimum, maximum):
    actual = _version_tuple(value)
    lower = _version_tuple(minimum)
    if not actual or not lower or actual[:len(lower)] < lower:
        return False
    if maximum.endswith(".x"):
        upper_prefix = _version_tuple(maximum[:-2])
        return bool(upper_prefix and actual[:len(upper_prefix)] <= upper_prefix)
    upper = _version_tuple(maximum)
    return bool(upper and actual[:len(upper)] <= upper)

def _record(name, required, expected, detected=None, path=None, source=None, compatible=False, remediation=""):
    return {
        "name": name,
        "required": bool(required),
        "requiredVersion": expected,
        "detectedVersion": detected,
        "resolvedPath": str(path) if path else None,
        "resolutionSource": source,
        "status": "compatible" if compatible else ("incompatible" if detected is not None else "missing"),
        "remediation": remediation if not compatible else ""
    }


def _host():
    system = platform.system().lower()
    os_name = {"windows": "windows", "darwin": "macos", "linux": "linux"}.get(system, system)
    machine = platform.machine().lower()
    arch = "aarch64" if machine in ("arm64", "aarch64") else "x86_64" if machine in ("amd64", "x86_64", "x64") else machine
    return {"os": os_name, "architecture": arch, "platformKey": f"{os_name}-{arch}"}


def _parse_local_properties(path):
    if not path or not path.is_file():
        return {}
    values = {}
    try:
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            stripped = line.strip()
            if not stripped or stripped.startswith(("#", "!")) or "=" not in stripped:
                continue
            key, value = stripped.split("=", 1)
            values[key.strip()] = value.strip().replace("\\:", ":").replace("\\\\", "\\")
    except OSError:
        return {}
    return values


def _studio_candidates(env):
    result = []
    configured = env.get("ANDROID_STUDIO")
    if configured:
        p = Path(configured).expanduser()
        if p.is_file():
            result.append(p)
        else:
            result.extend([p / "bin/studio", p / "bin/studio64.exe", p / "Contents/MacOS/studio"])
    for command in ("studio", "studio64.exe"):
        found = shutil.which(command)
        if found:
            result.append(Path(found))
    home = Path.home()
    if os.name == "nt":
        for variable in ("ProgramFiles", "ProgramFiles(x86)"):
            root = env.get(variable)
            if root:
                result.append(Path(root) / "Android/Android Studio/bin/studio64.exe")
    elif platform.system() == "Darwin":
        result.extend([
            Path("/Applications/Android Studio.app/Contents/MacOS/studio"),
            home / "Applications/Android Studio.app/Contents/MacOS/studio",
        ])
    else:
        result.append(Path("/opt/android-studio/bin/studio"))
        result.extend((home / ".local/share/Google").glob("AndroidStudio*/bin/studio"))
        result.extend((home / ".local/share/JetBrains/Toolbox/apps/AndroidStudio").glob("ch-*/**/bin/studio"))
    return result


def _studio_root(executable):
    p = executable.resolve()
    if p.parent.name == "MacOS" and p.parent.parent.name == "Contents":
        return p.parent.parent.parent
    if p.parent.name.lower() == "bin":
        return p.parent.parent
    return p.parent


def _studio_metadata(executable):
    root = _studio_root(executable)
    candidates = [root / "product-info.json", root / "Contents/product-info.json", root / "build.txt", root / "Contents/Resources/build.txt"]
    for candidate in candidates:
        try:
            if candidate.name == "product-info.json" and candidate.is_file():
                data = json.loads(candidate.read_text(encoding="utf-8"))
                version = data.get("version") or data.get("versionName")
                build = data.get("buildNumber")
                if version:
                    return str(version), str(build) if build else None
            if candidate.is_file():
                raw = candidate.read_text(encoding="utf-8", errors="replace").strip()
                if raw:
                    match = re.search(r"(\d{4}\.\d+\.\d+)", raw)
                    return (match.group(1) if match else raw), None
        except (OSError, ValueError):
            continue
    return None, None


def _sdk_config_candidates(host):
    home = Path.home()
    if host["os"] == "windows":
        appdata = Path(os.environ.get("APPDATA", home / "AppData/Roaming"))
        return list((appdata / "Google").glob("AndroidStudio*/options/other.xml"))
    if host["os"] == "macos":
        return list((home / "Library/Application Support/Google").glob("AndroidStudio*/options/other.xml"))
    return list((home / ".config/Google").glob("AndroidStudio*/options/other.xml"))


def _sdk_from_studio_config(host):
    home = Path.home()
    for config in _sdk_config_candidates(host):
        try:
            root = ET.parse(config).getroot()
            for node in root.iter():
                setting_key = node.attrib.get("key") or node.attrib.get("name")
                if setting_key in ("android.sdk.path", "sdkPath", "android.sdk.location"):
                    value = node.attrib.get("value")
                    if value:
                        value = value.replace("$USER_HOME$", str(home))
                        candidate = Path(value).expanduser()
                        if candidate.is_dir():
                            return candidate, f"android-studio-config:{config}"
        except (OSError, ET.ParseError):
            continue
    return None, None


def _resolve_sdk(project_dir, env, host):
    if project_dir:
        props = _parse_local_properties(project_dir / "local.properties")
        if props.get("sdk.dir"):
            candidate = Path(props["sdk.dir"]).expanduser()
            if candidate.is_dir():
                return candidate.resolve(), f"local.properties:{project_dir / 'local.properties'}"
    for key in ("ANDROID_SDK_ROOT", "ANDROID_HOME"):
        value = env.get(key)
        if value:
            candidate = Path(value).expanduser()
            if candidate.is_dir():
                return candidate.resolve(), f"environment:{key}"
    candidate, source = _sdk_from_studio_config(host)
    if candidate:
        return candidate.resolve(), source
    defaults = []
    if host["os"] == "windows":
        defaults.append(Path(env.get("LOCALAPPDATA", Path.home())) / "Android/Sdk")
    elif host["os"] == "macos":
        defaults.append(Path.home() / "Library/Android/sdk")
    else:
        defaults.append(Path.home() / "Android/Sdk")
    for candidate in defaults:
        if candidate.is_dir():
            return candidate.resolve(), "platform-default"
    return defaults[0], "platform-default (not present)"


def _resolve_ndk(sdk, project_dir, env, expected_version):
    """Resolve one explicit NDK installation without silently falling back from a bad override."""
    if project_dir:
        properties = _parse_local_properties(project_dir / "local.properties")
        configured = properties.get("ndk.dir")
        if configured:
            candidate = Path(configured).expanduser()
            if not candidate.is_absolute():
                candidate = project_dir / candidate
            return candidate.resolve() if candidate.is_dir() else candidate, f"local.properties:{project_dir / 'local.properties'}"
    for key in ("ANDROID_NDK_HOME", "ANDROID_NDK_ROOT"):
        configured = env.get(key)
        if configured:
            candidate = Path(configured).expanduser()
            return candidate.resolve() if candidate.is_dir() else candidate, f"environment:{key}"
    candidate = sdk / "ndk" / expected_version
    return candidate.resolve() if candidate.is_dir() else candidate, "sdk-side-by-side"


def _ndk_host_tags(host):
    """Return host tags actually shipped by the locked NDK r28c package."""
    os_name = host.get("os")
    architecture = host.get("architecture")
    if os_name == "windows" and architecture == "x86_64":
        return ("windows-x86_64",)
    if os_name == "macos":
        # NDK r28c's darwin-x86_64 prebuilt is a universal binary with Apple Silicon support.
        return ("darwin-x86_64",)
    if os_name == "linux" and architecture == "x86_64":
        return ("linux-x86_64",)
    # linux-arm64 was added in NDK r31, not the repository's locked r28c.
    # Windows ARM64 has no separately published NDK host package.
    return ()


def _ndk_prebuilt(ndk_root, host):
    candidates = [ndk_root / "toolchains/llvm/prebuilt" / tag for tag in _ndk_host_tags(host)]
    return next((candidate for candidate in candidates if candidate.is_dir()), candidates[0] if candidates else ndk_root / "toolchains/llvm/prebuilt/unsupported-host")


def _java_version(java):
    return _run_version([str(java), "-version"], [r'version "([^"]+)"', r'openjdk version "([^"]+)"'])


def _cli_gradle_java_home(project_dir, env):
    """Resolve the Gradle client/launcher JVM, not the daemon JVM.

    Gradle Daemon JVM criteria take precedence for the daemon. org.gradle.java.home
    configures the daemon and must not be misreported as the JVM that launches Wrapper.
    """
    if env.get("JAVA_HOME"):
        candidate = Path(env["JAVA_HOME"]).expanduser()
        # Accept JAVA_HOME as either the JDK root or its java executable, but never
        # fall back to PATH when an explicit override is invalid.
        if candidate.is_file() and candidate.name.lower() in ("java", "java.exe") and candidate.parent.name.lower() == "bin":
            candidate = candidate.parent.parent
        elif candidate.is_dir() and candidate.name.lower() == "bin":
            candidate = candidate.parent
        return (candidate.resolve() if candidate.is_dir() else candidate), "environment:JAVA_HOME"
    java = shutil.which("java")
    if java:
        return Path(java).resolve().parent.parent, "PATH:java"
    return None, None


def _gradle_daemon_jvm_criteria(project_dir, expected_version, expected_vendor):
    """Read the checked-in Gradle Daemon JVM criteria without executing Gradle."""
    path = project_dir / "gradle/gradle-daemon-jvm.properties"
    if not path.is_file():
        return path, None, None, False
    values = _parse_local_properties(path)
    version = values.get("toolchainVersion")
    vendor = values.get("toolchainVendor")
    # This lock deliberately has no toolchainUrl: no implicit JDK download is allowed.
    has_download_url = any(key.startswith("toolchainUrl.") for key in values)
    return path, version, vendor, version == str(expected_version) and vendor == expected_vendor and not has_download_url


def _android_studio_gradle_java_home(project_dir, env, studio):
    if project_dir:
        selected = None
        gradle_idea = project_dir / ".idea/gradle.xml"
        if gradle_idea.is_file():
            try:
                root = ET.parse(gradle_idea).getroot()
                for node in root.iter("option"):
                    if node.attrib.get("name") == "gradleJvm":
                        selected = node.attrib.get("value")
                        break
            except (OSError, ET.ParseError):
                return None, f".idea/gradle.xml could not be parsed: {gradle_idea}"
        if selected in ("#GRADLE_LOCAL_JAVA_HOME", "GRADLE_LOCAL_JAVA_HOME"):
            local_config = _parse_local_properties(project_dir / ".gradle/config.properties")
            value = local_config.get("java.home")
            if value and Path(value).expanduser().is_dir():
                return Path(value).expanduser().resolve(), f".gradle/config.properties (Android Studio Gradle JDK: {selected})"
            return None, ".idea/gradle.xml selects GRADLE_LOCAL_JAVA_HOME but .gradle/config.properties java.home is missing or invalid"
        if selected in ("#JAVA_HOME", "JAVA_HOME"):
            candidate = Path(env["JAVA_HOME"]).expanduser() if env.get("JAVA_HOME") else None
            if candidate and candidate.is_dir():
                return candidate.resolve(), ".idea/gradle.xml selects JAVA_HOME"
            return None, ".idea/gradle.xml selects JAVA_HOME but JAVA_HOME is missing or invalid"
        if selected and not selected.startswith("#"):
            candidate = Path(selected).expanduser()
            if candidate.is_dir():
                return candidate.resolve(), ".idea/gradle.xml:gradleJvm"
            return None, ".idea/gradle.xml gradleJvm path is missing or invalid"
        if selected == "#USE_PROJECT_JDK":
            return None, ".idea/gradle.xml selects the project JDK; resolve the configured Project SDK in Android Studio"
        if selected and selected.lower().startswith("jbr-") and studio:
            root = _studio_root(studio)
            for candidate in (root / "jbr", root / "jre", root / "Contents/jbr/Contents/Home"):
                if candidate.is_dir():
                    return candidate.resolve(), f".idea/gradle.xml selects bundled {selected}"
            return None, f".idea/gradle.xml selects {selected}, but bundled JBR was not found"
    if studio:
        root = _studio_root(studio)
        for candidate in (root / "jbr", root / "jre", root / "Contents/jbr/Contents/Home"):
            if candidate.is_dir():
                return candidate.resolve(), "android-studio-bundled-JBR (IDE Gradle JDK fallback)"
    return None, None

def _gradle_wrapper(project_dir, expected, distribution="bin", host_os=None,
                    wrapper_jar_sha256=None, distribution_sha256=None):
    if not project_dir:
        return None, None, None, "A generated project directory is required to inspect Gradle Wrapper."
    props = project_dir / "gradle/wrapper/gradle-wrapper.properties"
    jar = project_dir / "gradle/wrapper/gradle-wrapper.jar"
    host_os = host_os or _host()["os"]
    script = project_dir / ("gradlew.bat" if host_os == "windows" else "gradlew")
    if not props.is_file() or not jar.is_file() or not script.is_file() or (host_os != "windows" and not os.access(script, os.X_OK)):
        return None, None, None, "The generated project must contain gradlew, gradlew.bat, gradle-wrapper.properties and the official Gradle Wrapper JAR."
    try:
        content = props.read_text(encoding="utf-8", errors="replace")
    except OSError as exc:
        return None, None, None, f"Cannot read Gradle Wrapper properties: {exc}"
    match = re.search(r"^distributionUrl\s*=\s*.*?gradle-([0-9.]+)-(bin|all)\.zip\s*$", content, re.M)
    version = match.group(1) if match else None
    actual_distribution = match.group(2) if match else None
    if not version:
        return None, props, None, "Gradle Wrapper distributionUrl is missing or unrecognized."
    if version != expected or actual_distribution != distribution:
        return f"{version}-{actual_distribution}", props, False, f"Set Gradle Wrapper distributionUrl to gradle-{expected}-{distribution}.zip."
    distribution_match = re.search(r"^distributionSha256Sum\s*=\s*([0-9a-f]{64})\s*$", content, re.M)
    if not distribution_match or distribution_match.group(1) != distribution_sha256:
        return version, props, False, "Gradle Wrapper distributionSha256Sum is missing or differs from the official repository lock."
    try:
        if not zipfile.is_zipfile(jar):
            return version, jar, False, "Gradle Wrapper JAR is not a valid ZIP archive."
        actual_jar_sha = hashlib.sha256(jar.read_bytes()).hexdigest()
        if not wrapper_jar_sha256 or actual_jar_sha != wrapper_jar_sha256:
            return version, jar, False, "Gradle Wrapper JAR SHA-256 differs from the official repository lock."
        with zipfile.ZipFile(jar) as archive:
            if "org/gradle/wrapper/GradleWrapperMain.class" not in archive.namelist() or archive.testzip() is not None:
                return version, jar, False, "Gradle Wrapper JAR is corrupt or does not contain GradleWrapperMain."
    except (OSError, zipfile.BadZipFile):
        return version, jar, False, "Gradle Wrapper JAR cannot be read or is corrupt."
    return version, props, True, ""



def resolve_toolchain(lock_path=LOCK_PATH, project_dir=None, env=None):
    lock = load_lock(lock_path)
    env = dict(os.environ if env is None else env)
    project_dir = Path(project_dir).resolve() if project_dir else None
    host = _host()
    records = []
    supported = host["platformKey"] in lock.get("supportedHostPlatforms", [])
    records.append(_record("host-platform", True, lock.get("supportedHostPlatforms"), host["platformKey"], None, "platform", supported,
        "Use a supported Windows, macOS or Linux host architecture."))
    studio = next((p for p in _studio_candidates(env) if p.is_file()), None)
    studio_version = studio_build = None
    if studio:
        studio_version, studio_build = _studio_metadata(studio)
    agp_studio_ok = _within_version_range(lock["agp"]["version"], lock["androidStudio"]["agpCompatibility"]["minimum"], lock["androidStudio"]["agpCompatibility"]["maximum"])
    studio_ok = bool(studio and studio_version and _within_version_range(studio_version, lock["androidStudio"]["minimumVersion"], lock["androidStudio"]["maximumVersion"]) and agp_studio_ok)
    records.append(_record("android-studio", False, f'{lock["androidStudio"]["minimumVersion"]}..{lock["androidStudio"]["maximumVersion"]} with AGP {lock["agp"]["version"]}', studio_version, studio, "ANDROID_STUDIO/PATH/standard-install-location", studio_ok,
        "Install a stable Android Studio version meeting the lock's minimum and AGP compatibility range, or set ANDROID_STUDIO. Android Studio is optional for CLI builds."))
    if studio_build:
        records[-1]["buildNumber"] = studio_build
    sdk, sdk_source = _resolve_sdk(project_dir, env, host)
    records.append(_record("android-sdk-root", True, "configured Android SDK directory", "directory" if sdk.is_dir() else None, sdk if sdk.is_dir() else None, sdk_source, sdk.is_dir(), "Set sdk.dir in local.properties or ANDROID_SDK_ROOT / ANDROID_HOME to an installed Android SDK directory."))
    compile_sdk = lock["sdk"]["compileSdk"]
    platform_path = sdk / f"platforms/android-{compile_sdk}"
    android_jar = platform_path / "android.jar"
    platform_ready = platform_path.is_dir() and android_jar.is_file()
    records.append(_record("android-sdk-platform", True, f"android-{compile_sdk}", str(compile_sdk) if platform_ready else None, platform_path if platform_path.is_dir() else sdk, sdk_source, platform_ready,
        f"Install Android SDK Platform {compile_sdk}; verify platforms/android-{compile_sdk}/android.jar exists."))
    build_tools = sdk / "build-tools" / lock["sdk"]["buildTools"]
    # Resolve the package as a revisioned SDK component, not merely a directory
    # containing files with familiar names. Windows apksigner is shipped as a
    # batch launcher; the native tools use .exe. Unix hosts use extensionless files.
    build_tools_properties = build_tools / "source.properties"
    try:
        build_tools_text = build_tools_properties.read_text(encoding="utf-8", errors="replace")
    except OSError:
        build_tools_text = ""
    build_tools_match = re.search(r"^Pkg\.Revision\s*=\s*(.+)$", build_tools_text, re.M)
    build_tools_revision = build_tools_match.group(1).strip() if build_tools_match else None
    tool_filenames = {
        "aapt2": "aapt2.exe" if host["os"] == "windows" else "aapt2",
        "zipalign": "zipalign.exe" if host["os"] == "windows" else "zipalign",
        "apksigner": "lib/apksigner.jar" if host["os"] == "windows" else "apksigner",
    }
    tool_paths = {name: build_tools / filename for name, filename in tool_filenames.items()}
    missing_files = [name for name, path in tool_paths.items() if not path.is_file()]
    non_executable = [name for name, path in tool_paths.items()
                      if path.is_file() and host["os"] != "windows" and not os.access(path, os.X_OK)]
    missing_tools = missing_files + non_executable
    build_tools_status = (
        "compatible" if build_tools_revision == lock["sdk"]["buildTools"] and not missing_tools
        else "missing" if not build_tools.is_dir() or not build_tools_properties.is_file()
        else "incompatible"
    )
    build_tools_ready = build_tools_status == "compatible"
    build_tools_record = _record(
        "android-sdk-build-tools", True, lock["sdk"]["buildTools"], build_tools_revision,
        build_tools if build_tools.is_dir() else sdk / "build-tools", sdk_source, build_tools_ready,
        f"Install Android SDK Build-Tools {lock['sdk']['buildTools']}; verify source.properties Pkg.Revision and executable aapt2, zipalign and apksigner launchers."
    )
    build_tools_record["status"] = build_tools_status
    build_tools_record["packageRevision"] = build_tools_revision
    build_tools_record["executablePaths"] = {name: str(path) for name, path in tool_paths.items() if path.is_file()}
    build_tools_record["missingExecutables"] = missing_files
    build_tools_record["nonExecutableTools"] = non_executable
    build_tools_record["diagnosticCode"] = (
        "compatible" if build_tools_ready else
        "UnsupportedHost" if not supported else
        "MissingPackage" if not build_tools.is_dir() or not build_tools_properties.is_file() else
        "RevisionMismatch" if build_tools_revision != lock["sdk"]["buildTools"] else
        "MissingExecutable" if missing_files else "PermissionDenied"
    )
    records.append(build_tools_record)
    platform_tools = sdk / "platform-tools"
    adb = platform_tools / ("adb.exe" if host["os"] == "windows" else "adb")
    adb_exists = adb.is_file()
    adb_executable = adb_exists and (host["os"] == "windows" or os.access(adb, os.X_OK))
    adb_version = _run_version([str(adb), "version"], [r"^Version\s+([0-9.]+)"]) if adb_executable else None
    adb_record = _record("android-platform-tools", lock["sdk"]["platformTools"]["required"],
        "installed Platform-Tools with executable adb client", adb_version,
        adb if adb_exists else platform_tools, sdk_source, bool(adb_executable and adb_version),
        "Install Android SDK Platform-Tools from SDK Manager; verify platform-tools/adb is present and executable.")
    adb_record["diagnosticCode"] = (
        "compatible" if adb_executable and adb_version else
        "MissingPackage" if not platform_tools.is_dir() else
        "MissingExecutable" if not adb_exists else
        "PermissionDenied" if not adb_executable else "AdbVersionUnavailable"
    )
    adb_record["executable"] = adb_executable
    adb_record["versionVerification"] = "Invokes the SDK-selected adb client with 'version'; does not select a global PATH copy."
    if adb_exists:
        try:
            adb_record["sha256"] = hashlib.sha256(adb.read_bytes()).hexdigest()
        except OSError:
            adb_record["sha256"] = None
    records.append(adb_record)
    cmd_dir = sdk / "cmdline-tools"
    cmd_candidates = sorted([p for p in cmd_dir.iterdir() if p.is_dir() and p.name != "latest"], reverse=True) if cmd_dir.is_dir() else []
    cmd_candidates = ([cmd_dir / "latest"] if (cmd_dir / "latest").is_dir() else []) + cmd_candidates
    sdkmanager = next((p / "bin" / ("sdkmanager.bat" if host["os"] == "windows" else "sdkmanager") for p in cmd_candidates if (p / "bin" / ("sdkmanager.bat" if host["os"] == "windows" else "sdkmanager")).is_file()), None)
    cmd_revision = None
    if sdkmanager:
        try:
            cmd_props = (sdkmanager.parent.parent / "source.properties").read_text(encoding="utf-8", errors="replace")
            cmd_match = re.search(r"^Pkg\.Revision\s*=\s*(.+)$", cmd_props, re.M)
            cmd_revision = cmd_match.group(1).strip() if cmd_match else None
        except OSError:
            pass
    records.append(_record("android-command-line-tools", lock["sdk"]["commandLineTools"]["required"], "latest-installed", cmd_revision, sdkmanager, sdk_source, bool(sdkmanager and cmd_revision),
        "Install Android SDK Command-line Tools (latest) and verify its source.properties revision."))
    ndk_dir, ndk_source = _resolve_ndk(sdk, project_dir, env, lock["ndk"]["version"])
    ndk_props = ndk_dir / "source.properties"
    try:
        ndk_text = ndk_props.read_text(encoding="utf-8", errors="replace") if ndk_props.is_file() else ""
    except OSError:
        ndk_text = ""
    ndk_match = re.search(r"^Pkg\.Revision\s*=\s*(.+)$", ndk_text, re.M)
    ndk_version = ndk_match.group(1).strip() if ndk_match else None
    ndk_llvm = ndk_dir / "toolchains/llvm"
    ndk_ready = ndk_dir.is_dir() and ndk_version == lock["ndk"]["version"] and ndk_llvm.is_dir()
    records.append(_record("android-ndk", True, lock["ndk"]["version"], ndk_version, ndk_dir, ndk_source, ndk_ready,
        f"Install NDK (Side by side) {lock['ndk']['version']}; verify source.properties Pkg.Revision and toolchains/llvm."))

    ndk_prebuilt = _ndk_prebuilt(ndk_dir, host)
    ndk_bin = ndk_prebuilt / "bin"
    executable_suffix = ".exe" if host["os"] == "windows" else ""
    compiler_tools = ("clang", "clang++", "ld.lld")
    compiler_tools_ready = all((ndk_bin / (name + executable_suffix)).is_file() for name in compiler_tools)
    ndk_sysroot_ready = (ndk_prebuilt / "sysroot/usr/include").is_dir()
    ndk_cmake_toolchain = ndk_dir / "build/cmake/android.toolchain.cmake"
    ndk_toolchain_ready = ndk_ready and ndk_prebuilt.is_dir() and compiler_tools_ready and ndk_sysroot_ready and ndk_cmake_toolchain.is_file()
    records.append(_record(
        "android-ndk-toolchain", True,
        "host Clang/Clang++/LLD, sysroot and build/cmake/android.toolchain.cmake",
        ndk_prebuilt.name if ndk_prebuilt.is_dir() else None,
        ndk_prebuilt if ndk_prebuilt.is_dir() else ndk_dir,
        ndk_source,
        ndk_toolchain_ready,
        "Repair or reinstall the locked NDK; verify the host prebuilt compiler binaries, sysroot/usr/include and build/cmake/android.toolchain.cmake."
    ))

    # LLDB is a host-side NDK debugger, not a compiler or a substitute for
    # device-side lldb-server. Resolve it from the exact selected NDK host tag.
    lldb_names = ("lldb.exe", "lldb.cmd", "lldb.bat") if host["os"] == "windows" else ("lldb.sh", "lldb")
    lldb = next((ndk_bin / name for name in lldb_names if (ndk_bin / name).is_file()), ndk_bin / lldb_names[0])
    lldb_version = _run_version([str(lldb), "--version"],
                                [r"lldb version\s+([0-9.]+)", r"LLDB\s+([0-9.]+)"]) if lldb.is_file() else None
    lldb_executable = lldb.is_file() and (host["os"] == "windows" or os.access(lldb, os.X_OK))
    lldb_ready = ndk_ready and lldb_executable and bool(lldb_version)
    records.append(_record(
        "android-lldb", False, "NDK-matched LLDB host client", lldb_version,
        lldb if lldb.is_file() else ndk_bin, ndk_source, lldb_ready,
        "Install/repair the locked Android NDK and verify its host client (lldb.sh on Linux/macOS or the Windows LLDB launcher); do not substitute a debugger from another LLVM/NDK revision."
    ))
    records[-1]["diagnosticCode"] = "compatible" if lldb_ready else ("DebuggerUnavailable" if not lldb_executable else "DebuggerVersionUnavailable")
    records[-1]["verification"] = "The selected NDK host LLDB launcher is invoked with --version; device attach additionally requires the matching per-ABI lldb-server."

    server_arches = {"arm64-v8a": "aarch64", "x86_64": "x86_64"}
    server_paths = {}
    for abi, server_arch in server_arches.items():
        candidates = []
        for library_dir in ("lib", "lib64"):
            candidates.extend(ndk_prebuilt.glob(f"{library_dir}/clang/*/lib/linux/{server_arch}/lldb-server"))
        found = next((item for item in candidates if item.is_file()), None)
        if found:
            server_paths[abi] = str(found)
    server_ready = ndk_ready and set(server_paths) == set(server_arches)
    records.append(_record(
        "android-lldb-server", False, ["arm64-v8a", "x86_64"],
        ",".join(sorted(server_paths)) if server_paths else None,
        ndk_prebuilt, ndk_source, server_ready,
        "Repair the locked NDK and verify the matching lldb-server binaries under toolchains/llvm/prebuilt/<host>/lib[64]/clang/<version>/lib/linux/<abi-arch>/."
    ))
    records[-1]["serverPathsByAbi"] = server_paths
    records[-1]["diagnosticCode"] = "compatible" if server_ready else "DebuggerServerUnavailable"
    records[-1]["verification"] = "Host-side presence of matching NDK lldb-server binaries is checked for each supported ABI; actual ADB transfer, launch and attach must be device-tested."

    ndk_stack_name = "ndk-stack.cmd" if host["os"] == "windows" else "ndk-stack"
    ndk_stack = ndk_dir / ndk_stack_name
    if not ndk_stack.is_file() and host["os"] == "windows":
        ndk_stack = ndk_dir / "ndk-stack"
    records.append(_record(
        "android-ndk-stack", False, "NDK-matched ndk-stack", "present" if ndk_stack.is_file() else None,
        ndk_stack if ndk_stack.is_file() else ndk_dir, ndk_source, ndk_stack.is_file(),
        "Repair the locked NDK installation; ndk-stack is required for offline native tombstone symbolication."
    ))
    records[-1]["diagnosticCode"] = "compatible" if ndk_stack.is_file() else "ToolMissing"
    records[-1]["verification"] = "NDK ndk-stack entrypoint presence is checked; execution against a real tombstone and matching symbols is a separate acceptance test."
    cmake_bin = sdk / "cmake" / lock["cmake"]["version"] / "bin" / ("cmake.exe" if host["os"] == "windows" else "cmake")
    cmake_path = cmake_bin if cmake_bin.is_file() else None
    cmake_version = _run_version([str(cmake_path), "--version"], [r"cmake version\s+([0-9.]+)"]) if cmake_path else None
    records.append(_record("cmake", True, lock["cmake"]["version"], cmake_version, cmake_path or cmake_bin, sdk_source, cmake_version == lock["cmake"]["version"],
        f"Install CMake {lock['cmake']['version']} using Android SDK Manager."))
    java_home, java_source = _cli_gradle_java_home(project_dir, env)
    java = java_home / "bin" / ("java.exe" if host["os"] == "windows" else "java") if java_home else None
    java_version = _java_version(java) if java and java.is_file() else None
    java_major_match = re.match(r"(\d+)", java_version or "")
    java_major = int(java_major_match.group(1)) if java_major_match else None
    java_properties_command = [str(java), "-XshowSettings:properties", "-version"] if java and java.is_file() else None
    java_vendor = _run_version(java_properties_command, [r"java.vendor\s*=\s*(.+)"]) if java_properties_command else None
    java_architecture = _run_version(java_properties_command, [r"os.arch\s*=\s*(.+)"]) if java_properties_command else None
    normalized_java_arch = {"amd64": "x86_64", "x86_64": "x86_64",
                            "aarch64": "aarch64", "arm64": "aarch64"}.get((java_architecture or "").lower())
    approved_vendor = lock["jdk"]["runtime"]["vendorPolicy"]
    vendor_ok = (approved_vendor == "ADOPTIUM" and bool(java_vendor)
                 and any(token in java_vendor.lower() for token in ("adoptium", "temurin", "eclipse foundation")))
    jdk_ok = (java_major == lock["jdk"]["runtimeMajor"] and vendor_ok
              and normalized_java_arch == host["architecture"])
    records.append(_record("gradle-jdk", True, lock["jdk"]["version"], java_version, java_home, java_source, jdk_ok,
        f"Use a complete JDK {lock['jdk']['version']} whose approved Adoptium/Temurin java.vendor and os.arch match the host architecture; inspect JAVA_HOME and the JDK installation."))
    records[-1]["vendor"] = java_vendor
    records[-1]["vendorPolicy"] = approved_vendor
    records[-1]["jdkArchitecture"] = java_architecture
    records[-1]["distributionIntegrity"] = "not-verifiable-from-existing-installation"
    records[-1]["verification"] = "Runtime feature version, java.vendor and os.arch are read from the selected JVM; installer origin and distribution checksum cannot be proven from an existing installation."
    if java_home:
        suffix = ".exe" if host["os"] == "windows" else ""
        required_jdk_tools = ("javac", "jar", "javadoc", "jarsigner", "keytool")
        missing_jdk_tools = [name for name in required_jdk_tools if not (java_home / "bin" / (name + suffix)).is_file()]
        compiler_path = java_home / "bin" / ("javac" + suffix)
        compiler_version = _run_version([str(compiler_path), "-version"],
                                        [r"javac\s+([0-9][^\s]*)", r"([0-9][^\s]*)"]) if compiler_path.is_file() else None
        compiler_match = re.match(r"(\d+)", compiler_version or "")
        compiler_major = int(compiler_match.group(1)) if compiler_match else None
        compiler_ok = not missing_jdk_tools and compiler_major == lock["jdk"]["runtimeMajor"]
        records.append(_record("java-compiler-and-jdk-tools", True, lock["jdk"]["version"],
            compiler_version, compiler_path if compiler_path.is_file() else java_home / "bin",
            java_source, compiler_ok,
            "Install a complete JDK (not a JRE); java, javac, jar, javadoc, jarsigner and keytool must exist, and javac must match the locked runtime major."))
        records[-1]["verification"] = "JDK utility presence and javac feature version checked; vendor provenance and installer checksum are not inferred from an installed directory."
        if missing_jdk_tools:
            records[-1]["remediation"] += " Missing tools: " + ", ".join(missing_jdk_tools) + "."
    else:
        records.append(_record("java-compiler-and-jdk-tools", True, lock["jdk"]["version"], None, None,
            java_source, False, "Install a complete JDK containing javac, jar, javadoc, jarsigner and keytool."))
    if project_dir:
        criteria_path, criteria_version, criteria_vendor, criteria_ok = _gradle_daemon_jvm_criteria(
            project_dir, lock["jdk"]["runtimeMajor"], lock["jdk"]["runtime"]["vendorPolicy"])
        records.append(_record("gradle-daemon-jvm-criteria", True,
            str(lock["jdk"]["runtimeMajor"]), criteria_version, criteria_path,
            "generated-project:gradle/gradle-daemon-jvm.properties", criteria_ok,
            "Generate gradle/gradle-daemon-jvm.properties with toolchainVersion=17 and toolchainVendor=ADOPTIUM; omit toolchainUrl entries so the resolver never downloads a JDK implicitly."))
        records[-1]["vendor"] = criteria_vendor
        records[-1]["verification"] = "Gradle Daemon JVM feature version and Adoptium vendor criteria are inspected; Wrapper --version reports the daemon requirement, not the live daemon process identity."
    ide_java_home, ide_java_source = _android_studio_gradle_java_home(project_dir, env, studio)
    ide_java = ide_java_home / "bin" / ("java.exe" if host["os"] == "windows" else "java") if ide_java_home else None
    ide_java_version = _java_version(ide_java) if ide_java and ide_java.is_file() else None
    ide_java_major_match = re.match(r"(\d+)", ide_java_version or "")
    ide_java_major = int(ide_java_major_match.group(1)) if ide_java_major_match else None
    records.append(_record("android-studio-gradle-jdk", False, lock["jdk"]["version"], ide_java_version, ide_java_home, ide_java_source, ide_java_major == lock["jdk"]["runtimeMajor"],
        f"Select JDK {lock['jdk']['version']} in Android Studio Settings > Build Tools > Gradle, or configure the project's .idea/gradle.xml and .gradle/config.properties."))

    jbr_home = None
    if studio:
        studio_root = _studio_root(studio)
        jbr_home = next((candidate for candidate in (
            studio_root / "jbr", studio_root / "jre",
            studio_root / "Contents/jbr/Contents/Home"
        ) if candidate.is_dir()), None)
    jbr_java = jbr_home / "bin" / ("java.exe" if host["os"] == "windows" else "java") if jbr_home else None
    jbr_version = _java_version(jbr_java) if jbr_java and jbr_java.is_file() else None
    records.append(_record("android-studio-jbr", False, "Android Studio bundled runtime",
        jbr_version, jbr_home, "android-studio-bundled-JBR" if jbr_home else None,
        bool(jbr_version), "Use the JetBrains Runtime bundled with Android Studio to launch the IDE; do not force STUDIO_JDK without a documented need."))

    if project_dir:
        gradle_version, wrapper_path, wrapper_ok, wrapper_diag = _gradle_wrapper(project_dir, lock["gradle"]["version"], lock["gradle"]["distribution"], host["os"], lock["gradle"]["wrapperJarSha256"], lock["gradle"]["distributionSha256Sum"])
        records.append(_record("gradle-wrapper", True, lock["gradle"]["version"], gradle_version, wrapper_path, "generated-project:gradle/wrapper", wrapper_ok is True, wrapper_diag))
        records[-1]["verification"] = "Cross-platform launchers, official Wrapper JAR ZIP/class contents and SHA-256, pinned distribution URL and official distribution SHA-256 inspected; wrapper execution still required."
        build_script = project_dir / "build.gradle.kts"
        try:
            build_text = build_script.read_text(encoding="utf-8", errors="replace")
        except OSError:
            build_text = ""
        agp_match = re.search(r'com\.android\.application["\']\)?\s*version\s*["\']([^"\']+)', build_text)
        agp_version = agp_match.group(1) if agp_match else None
        settings_file = project_dir / "settings.gradle.kts"
        try:
            settings_text = settings_file.read_text(encoding="utf-8", errors="replace")
        except OSError:
            settings_text = ""
        repository_blocks = re.findall(r"repositories\s*\{([^{}]*)\}", settings_text)
        repository_names = [
            re.findall(r"([A-Za-z][A-Za-z0-9]*)\s*\(\s*\)", block)
            for block in repository_blocks
        ]
        repository_policy_ok = repository_names == [
            lock["repositories"]["pluginManagement"],
            lock["repositories"]["dependencyResolutionManagement"],
        ] and "RepositoriesMode.FAIL_ON_PROJECT_REPOS" in settings_text
        agp_ok = (
            agp_version == lock["agp"]["version"]
            and _version_tuple(lock["gradle"]["version"]) >= _version_tuple(lock["gradle"]["minimumForAgp"])
            and repository_policy_ok
        )
        records.append(_record("android-gradle-plugin", True, lock["agp"]["version"], agp_version, build_script if build_text else None, "generated-project:build.gradle.kts", agp_ok,
            f"Use AGP {lock['agp']['version']} with Gradle {lock['gradle']['version']} and JDK {lock['jdk']['version']}; review the official compatibility matrix before changing any member."))
        records[-1]["verification"] = "Pinned AGP declaration and Gradle minimum checked; plugin/dependency repository blocks must exactly match the lock; successful Gradle sync/build is still required to resolve artifacts."
        repository_policy_expected = "pluginManagement=google; dependencyResolutionManagement=google,mavenCentral; insecureProtocol=false; mavenLocal=false"
        repository_policy_detected = ";".join(",".join(names) for names in repository_names) if repository_blocks else None
        records.append(_record("android-gradle-repository-policy", True, repository_policy_expected, repository_policy_detected, settings_file if settings_text else None, "generated-project:settings.gradle.kts", repository_policy_ok,
            "Regenerate the project from the locked template; use Google Maven only for plugins and Google Maven plus Maven Central for dependencies, with FAIL_ON_PROJECT_REPOS."))
        records[-1]["verification"] = "Repository blocks compared in order with the repository lock; this does not prove remote artifact availability."
        app_build = project_dir / "app/build.gradle.kts"
        try:
            app_text = app_build.read_text(encoding="utf-8", errors="replace")
        except OSError:
            app_text = ""
        app_plugin_present = bool(re.search(r'plugins\s*\{[^}]*id\(["\']com\.android\.application["\']\)[^}]*\}', app_text, re.S))
        app_plugin_has_version = bool(re.search(r'id\(["\']com\.android\.application["\']\)\s*version', app_text))
        if not app_plugin_present:
            records.append(_record("android-application-plugin-wiring", True, "app module applies the root-pinned com.android.application plugin without a second version", None, app_build if app_text else None, "generated-project:app/build.gradle.kts", False,
                "Apply com.android.application in app/build.gradle.kts without declaring a version; keep the single pinned version in the root build.gradle.kts."))
        elif app_plugin_has_version:
            records.append(_record("android-application-plugin-wiring", True, "app module applies the root-pinned com.android.application plugin without a second version", "module-local-version", app_build, "generated-project:app/build.gradle.kts", False,
                "Remove the module-local plugin version; keep the single pinned version in the root build.gradle.kts."))
            records[-1]["status"] = "incompatible"
        else:
            records.append(_record("android-application-plugin-wiring", True, "app module applies the root-pinned com.android.application plugin without a second version", "configured", app_build, "generated-project:app/build.gradle.kts", True, ""))
        records[-1]["verification"] = "App plugin ID and absence of a module-local version checked; successful Gradle configuration is still required."
        game_activity = lock["gameActivity"]
        dependency = f"{game_activity['group']}:{game_activity['artifact']}"
        activity_match = re.search(re.escape(dependency) + r':([0-9.]+)', app_text)
        activity_version = activity_match.group(1) if activity_match else None
        records.append(_record("android-game-activity", True, game_activity["version"], activity_version, app_build if app_text else None, "generated-project:app/build.gradle.kts", activity_version == game_activity["version"],
            f"Declare {dependency}:{game_activity['version']} in the generated app Gradle dependencies and verify resolution during Gradle sync/build."))
        records[-1]["verification"] = "Declared dependency only; successful Gradle sync/build must resolve the artifact."
    else:
        # These checks are properties of a generated Android application, not of the
        # host SDK installation. A host-only CI probe must not fail strict toolchain
        # readiness merely because no application export has been generated yet.
        for name, expected, remediation in (
            ("gradle-wrapper", lock["gradle"]["version"],
             "Generate an Android export and validate its pinned Gradle Wrapper."),
            ("android-gradle-plugin", lock["agp"]["version"],
             "Generate an Android export and validate its pinned AGP and repository policy."),
            ("android-gradle-repository-policy",
             "pluginManagement=google; dependencyResolutionManagement=google,mavenCentral; insecureProtocol=false; mavenLocal=false",
             "Generate an Android export and validate its Gradle repository policy."),
            ("android-application-plugin-wiring",
             "app module applies the root-pinned com.android.application plugin without a second version",
             "Generate an Android export and validate the application module plugin wiring."),
            ("android-game-activity", lock["gameActivity"]["version"],
             "Generate an Android export and validate the locked GameActivity dependency."),
        ):
            item = _record(name, False, expected, None, None, "generated-project:not-supplied",
                           False, remediation)
            item["status"] = "not-inspected"
            item["verification"] = "Not applicable to a host-only toolchain probe; validate after generating an Android application project."
            records.append(item)
    emulator = sdk / "emulator" / ("emulator.exe" if host["os"] == "windows" else "emulator")
    emulator_version = _run_version([str(emulator), "-version"], [r"version\s+([0-9.]+)"]) if emulator.is_file() else None
    records.append(_record("android-emulator", False, "optional", emulator_version, emulator if emulator.is_file() else sdk / "emulator", sdk_source, bool(emulator_version),
        "Optional: install Android Emulator and a matching system image, or use a physical device."))
    for item in records:
        item["hostOS"] = host["os"]
        item["hostArchitecture"] = host["architecture"]

    # Execute selected toolchain binaries; do not infer usability from file presence.
    # Probes are bounded, read-only, and never download or mutate SDK state.
    def _probe_tool(name, executable, args, required, expected_pattern, remediation):
        detected = None
        detail = None
        if executable and Path(executable).is_file() and (host["os"] == "windows" or os.access(executable, os.X_OK)):
            try:
                completed = subprocess.run([str(executable), *args], capture_output=True,
                    text=True, timeout=20, check=False,
                    env={**env, "ANDROID_HOME": str(sdk), "ANDROID_SDK_ROOT": str(sdk)})
                output = (completed.stdout or "") + "\n" + (completed.stderr or "")
                match = re.search(expected_pattern, output, re.IGNORECASE | re.MULTILINE)
                detected = match.group(1).strip() if match and match.lastindex else (match.group(0).strip() if match else None)
                detail = {"exitCode": completed.returncode, "outputExcerpt": output.strip()[:1200]}
                ok = (completed.returncode == 0 or (name == "zipalign-execution" and detected is not None)) and detected is not None
            except (OSError, subprocess.TimeoutExpired) as exc:
                ok = False
                detail = {"error": str(exc)}
        else:
            ok = False
            detail = {"error": "selected executable is absent or not executable"}
        record = _record(name, required, "successful bounded executable probe", detected,
            executable, "resolved-installed-tool", ok, remediation)
        record["probe"] = detail
        record["diagnosticCode"] = "compatible" if ok else (
            "ToolMissing" if not executable or not Path(executable).is_file() else "ToolExecutionFailed")
        records.append(record)

    if sdkmanager:
        _probe_tool("android-sdkmanager-execution", sdkmanager, ["--version"], True,
            r"([0-9]+(?:\.[0-9]+){1,3})",
            "Repair Android SDK Command-line Tools; sdkmanager --version must complete successfully.")
    else:
        records.append(_record("android-sdkmanager-execution", True, "successful sdkmanager --version",
            None, None, sdk_source, False, "Install Android SDK Command-line Tools and verify sdkmanager --version."))

    for tool_name, tool_path, arguments, pattern in (
        ("aapt2-execution", tool_paths["aapt2"], ["version"], r"([0-9]+(?:\.[0-9]+){1,3})"),
        ("zipalign-execution", tool_paths["zipalign"], ["-h"], r"(zipalign|usage)"),
        ("apksigner-execution", tool_paths["apksigner"], ["version"], r"([0-9]+(?:\.[0-9]+){1,3})"),
    ):
        if tool_path.is_file():
            probe_executable, probe_arguments = tool_path, arguments
            if tool_name == "apksigner-execution" and tool_path.suffix.lower() == ".jar":
                probe_executable, probe_arguments = java, ["-jar", str(tool_path), *arguments]
            _probe_tool(tool_name, probe_executable, probe_arguments, True, pattern,
                f"Repair Android Build-Tools {lock['sdk']['buildTools']} and verify {tool_name} runs successfully.")
        else:
            records.append(_record(tool_name, True, "successful executable probe", None,
                tool_path, sdk_source, False, f"Install Android Build-Tools {lock['sdk']['buildTools']}."))

    # Compile a real translation unit for both Android ABIs without creating artifacts.
    compiler = ndk_bin / ("clang++" + executable_suffix)
    compiler_smoke = {}
    if compiler.is_file() and ndk_toolchain_ready:
        import tempfile
        with tempfile.TemporaryDirectory(prefix="gplatform-ndk-probe-") as temporary:
            source_file = Path(temporary) / "probe.cpp"
            source_file.write_text("#include <cstdint>\nint main() { std::uint32_t value = 7; return value == 7 ? 0 : 1; }\n", encoding="utf-8")
            for abi, target in (("arm64-v8a", "aarch64-linux-android29"), ("x86_64", "x86_64-linux-android29")):
                try:
                    result = subprocess.run([str(compiler), f"--target={target}",
                        "--sysroot=" + str(ndk_prebuilt / "sysroot"), "-fsyntax-only", str(source_file)],
                        capture_output=True, text=True, timeout=30, check=False)
                    compiler_smoke[abi] = {"passed": result.returncode == 0, "exitCode": result.returncode,
                        "outputExcerpt": ((result.stdout or "") + "\n" + (result.stderr or "")).strip()[:1200]}
                except (OSError, subprocess.TimeoutExpired) as exc:
                    compiler_smoke[abi] = {"passed": False, "error": str(exc)}
    else:
        compiler_smoke = {abi: {"passed": False, "error": "NDK clang++ unavailable"}
            for abi in ("arm64-v8a", "x86_64")}
    compiler_smoke_ok = all(item.get("passed") for item in compiler_smoke.values())
    records.append(_record("android-ndk-abi-compiler-smoke", True,
        "NDK clang++ initializes Android API 29 sysroot for arm64-v8a and x86_64",
        "both ABI probes passed" if compiler_smoke_ok else "one or more ABI probes failed",
        compiler, ndk_source, compiler_smoke_ok,
        "Repair the locked NDK host compiler/sysroot; both arm64-v8a and x86_64 target syntax probes must pass."))
    records[-1]["abiProbes"] = compiler_smoke
    records[-1]["diagnosticCode"] = "compatible" if compiler_smoke_ok else "NdkTargetProbeFailed"

    # Verify that locked CMake and the selected NDK can configure an Android project.
    cmake_probe = {"passed": False, "error": "CMake or NDK toolchain file unavailable"}
    if cmake_path and ndk_cmake_toolchain.is_file() and cmake_version == lock["cmake"]["version"]:
        import tempfile
        with tempfile.TemporaryDirectory(prefix="gplatform-cmake-android-probe-") as temporary:
            root = Path(temporary)
            (root / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.22)\nproject(GPlatformToolchainProbe LANGUAGES C CXX)\n", encoding="utf-8")
            try:
                result = subprocess.run([str(cmake_path), "-S", str(root), "-B", str(root / "build"),
                    "-DCMAKE_TOOLCHAIN_FILE=" + str(ndk_cmake_toolchain),
                    "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-29"],
                    capture_output=True, text=True, timeout=90, check=False)
                cmake_probe = {"passed": result.returncode == 0, "exitCode": result.returncode,
                    "outputExcerpt": ((result.stdout or "") + "\n" + (result.stderr or "")).strip()[-3000:]}
            except (OSError, subprocess.TimeoutExpired) as exc:
                cmake_probe = {"passed": False, "error": str(exc)}
    records.append(_record("android-cmake-ndk-configure-smoke", True,
        "locked CMake configures Android arm64-v8a with selected NDK",
        "configure passed" if cmake_probe.get("passed") else "configure failed",
        cmake_path, ndk_source, bool(cmake_probe.get("passed")),
        "Repair the locked CMake/NDK pair; a minimal Android CMake configure using the NDK toolchain must succeed."))
    records[-1]["probe"] = cmake_probe
    records[-1]["diagnosticCode"] = "compatible" if cmake_probe.get("passed") else "CMakeNdkConfigureFailed"

    required_records = [item for item in records if item["required"]]
    report = {
        "schema": "gplatform.android-toolchain-report.v1",
        "lockSchema": lock["schema"],
        "lockVersion": lock["lockVersion"],
        "reviewedOn": lock["reviewedOn"],
        "host": host,
        "projectDirectory": str(project_dir) if project_dir else None,
        "androidSdk": {"resolvedPath": str(sdk) if sdk.exists() else None, "resolutionSource": sdk_source},
        "androidStudioPolicy": lock["androidStudio"],
        "buildPolicy": {"agp": lock["agp"], "gradle": lock["gradle"], "jdk": lock["jdk"], "ndk": lock["ndk"], "cmake": lock["cmake"], "sdk": lock["sdk"], "gameActivity": lock["gameActivity"]},
        "ready": all(item["status"] == "compatible" for item in required_records),
        "components": records,
        "diagnostics": {
            "androidStudioRequiredForCliBuild": False,
            "globalGradleUsedForBuild": False,
            "globalGradleMayOnlyBootstrapWrapper": False,
            "sdkOrPathMutated": False,
            "resolverDownloadsPerformed": False,
            "signingSecretsRead": False
        }
    }
    validate_instance(report, "gplatform-android-toolchain-report.v1.schema.json", "Android toolchain report")
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description="Read-only GPlatform Android toolchain readiness check.")
    parser.add_argument("--project-dir", type=Path, help="Generated Android project; used to inspect local.properties, Gradle Wrapper and AGP.")
    parser.add_argument("--lock", type=Path, default=LOCK_PATH)
    parser.add_argument("--output", type=Path, help="Optional JSON report destination.")
    parser.add_argument("--strict", action="store_true", help="Return exit code 2 when any required component is missing or incompatible.")
    args = parser.parse_args(argv)
    try:
        report = resolve_toolchain(args.lock, args.project_dir)
        rendered = json.dumps(report, indent=2, ensure_ascii=False)
        if args.output:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            temp = args.output.with_suffix(args.output.suffix + ".tmp")
            temp.write_text(rendered + "\n", encoding="utf-8")
            os.replace(temp, args.output)
        print(rendered)
        return 0 if report["ready"] or not args.strict else 2
    except (OSError, ValueError, ToolchainError) as exc:
        print(json.dumps({"schema": "gplatform.android-toolchain-report.v1", "ready": False, "error": str(exc)}), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
