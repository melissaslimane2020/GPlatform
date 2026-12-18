#!/usr/bin/env python3
"""Reproducible Android Gradle build and artifact verification for GPlatform exports."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import zipfile
from pathlib import Path, PurePosixPath
import xml.etree.ElementTree as ET

from gplatform_android_toolchain import ToolchainError, resolve_toolchain
from gplatform_android_symbols import SymbolError, build_manifest as build_native_symbol_manifest

class BuildError(RuntimeError):
    pass

def require(condition: bool, message: str) -> None:
    if not condition:
        raise BuildError(message)

def _component(report: dict, name: str) -> dict:
    return next((item for item in report.get("components", []) if item.get("name") == name), {})

def _run(command: list[str], *, cwd: Path, env: dict, timeout: int) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(command, cwd=cwd, env=env, capture_output=True,
                              text=True, errors="replace", timeout=timeout, shell=False)
    except subprocess.TimeoutExpired as exc:
        raise BuildError(f"Command timed out after {timeout}s: {command[0]}") from exc
    except OSError as exc:
        raise BuildError(f"Cannot execute {command[0]}: {exc}") from exc

def _gradle_jvm_metadata(output: str, expected_major: int) -> dict:
    """Validate the JVM selected by the actual generated Gradle Wrapper invocation."""
    launcher = re.search(r"^Launcher JVM:\s*(.+)$", output, re.MULTILINE)
    daemon = re.search(r"^Daemon JVM:\s*(.+)$", output, re.MULTILINE)
    require(launcher is not None, "Gradle --version did not report its Launcher JVM")
    require(daemon is not None, "Gradle --version did not report its Daemon JVM criteria")
    launcher_major = re.match(r"(\d+)", launcher.group(1).strip())
    daemon_major = re.search(r"(?:Java\s+)?(\d+)(?:\.\d+)?", daemon.group(1))
    require(launcher_major is not None and int(launcher_major.group(1)) == expected_major,
            f"Gradle Wrapper Launcher JVM does not match locked JDK {expected_major}: {launcher.group(1)}")
    require(daemon_major is not None and int(daemon_major.group(1)) == expected_major,
            f"Gradle Daemon JVM criteria do not match locked JDK {expected_major}: {daemon.group(1)}")
    gradle_version = re.search(r"^Gradle\s+([0-9.]+)", output, re.MULTILINE)
    return {
        "gradleVersion": gradle_version.group(1) if gradle_version else None,
        "launcherJvm": launcher.group(1).strip(),
        "daemonJvmCriteria": daemon.group(1).strip(),
        "lockedFeatureVersion": expected_major,
        "verification": "wrapper --version"
    }

def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()

def _write_native_symbol_manifest(project: Path, report_dir: Path, artifact_report: dict,
                                   manifest: dict, variant: str, symbol_archive: Path | None,
                                   selected_abis: list[str], toolchain_metadata: dict) -> dict:
    source_revision = manifest.get("sourceRevision")
    require(isinstance(source_revision, str) and re.fullmatch(
        r"[0-9a-fA-F]{40}|[0-9a-fA-F]{64}", source_revision) is not None,
        "Native symbol manifest requires the exact sourceRevision used for this export")
    libraries_root = project / "app/src/main/jniLibs"
    symbols_root = symbol_archive if symbol_archive else libraries_root
    require(libraries_root.is_dir(), "Staged ABI-scoped native libraries are missing; cannot create LLDB symbol manifest")
    try:
        symbol_manifest = build_native_symbol_manifest(
            libraries_root, symbols_root, variant=variant,
            source_revision=source_revision, export_id=manifest["exportId"],
            artifact_sha256=artifact_report["sha256"], abis=selected_abis,
            toolchain=toolchain_metadata)
    except (SymbolError, OSError, ValueError, KeyError) as exc:
        raise BuildError(f"Native symbol integrity gate failed: {exc}") from exc
    destination = report_dir / f"native-symbol-manifest-{variant}.json"
    temporary = destination.with_suffix(destination.suffix + ".tmp")
    temporary.write_text(json.dumps(symbol_manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    temporary.replace(destination)
    return {
        "status": "build-id-and-dwarf-verified",
        "manifestPath": str(destination.resolve()),
        "manifestSha256": _sha256(destination),
        "artifactSha256": artifact_report["sha256"],
        "nativeArtifactCount": len(symbol_manifest["nativeArtifacts"]),
        "abiInventory": symbol_manifest["abiInventory"]
    }

def _elf_load_alignment(path: Path) -> list[int]:
    """Return PT_LOAD p_align values for little-endian ELF32/ELF64 shared objects."""
    data = path.read_bytes()
    require(len(data) >= 52 and data[:4] == b"\x7fELF", f"Not an ELF shared library: {path.name}")
    require(data[5] == 1, f"Unsupported non-little-endian ELF: {path.name}")
    elf_class = data[4]
    if elf_class == 2:
        require(len(data) >= 64, f"Truncated ELF64 header: {path.name}")
        phoff = struct.unpack_from("<Q", data, 32)[0]
        phentsize, phnum = struct.unpack_from("<HH", data, 54)
        fmt, minimum = "<IIQQQQQQ", 56
    elif elf_class == 1:
        phoff = struct.unpack_from("<I", data, 28)[0]
        phentsize, phnum = struct.unpack_from("<HH", data, 42)
        fmt, minimum = "<IIIIIIII", 32
    else:
        raise BuildError(f"Unsupported ELF class in {path.name}")
    require(phentsize >= minimum and phnum > 0 and phoff + phentsize * phnum <= len(data),
            f"Invalid ELF program-header table: {path.name}")
    alignments = []
    for index in range(phnum):
        entry = data[phoff + index * phentsize: phoff + (index + 1) * phentsize]
        values = struct.unpack_from(fmt, entry)
        p_type = values[0]
        if p_type == 1:
            alignment = values[7]
            offset = values[2] if elf_class == 2 else values[1]
            virtual_address = values[3] if elf_class == 2 else values[2]
            require(alignment in (0, 1) or (alignment & (alignment - 1)) == 0,
                    f"Invalid non-power-of-two PT_LOAD alignment in {path.name}: {alignment}")
            if alignment > 1:
                require(offset % alignment == virtual_address % alignment,
                        f"PT_LOAD offset/address alignment mismatch in {path.name}")
            alignments.append(alignment)
    require(alignments, f"No PT_LOAD segments found in {path.name}")
    return alignments

def _verify_signature(apk: Path, apksigner: Path, *, cwd: Path, env: dict, timeout: int,
                      java: Path | None = None) -> dict:
    command = ([str(java), "-jar", str(apksigner)] if apksigner.suffix.lower() == ".jar"
               else [str(apksigner)])
    result = _run(command + ["verify", "--verbose", "--print-certs", str(apk)],
                  cwd=cwd, env=env, timeout=timeout)
    require(result.returncode == 0, "APK signature verification failed: " + (result.stdout + result.stderr)[-6000:])
    details = (result.stdout + result.stderr)[-6000:]
    match = re.search(r"certificate SHA-256 digest:\s*([0-9a-fA-F]{64})", details, re.IGNORECASE)
    require(match is not None, "apksigner did not expose the signer certificate SHA-256 fingerprint")
    return {"verified": True, "certificateSha256": match.group(1).lower(), "details": details}

def _verify_bundle_signature(bundle: Path, jarsigner: Path, keytool: Path, *, cwd: Path, env: dict, timeout: int) -> dict:
    """Verify the JAR signature covering an Android App Bundle before it can pass release validation."""
    result = _run([str(jarsigner), "-verify", "-verbose", "-certs", str(bundle)],
                  cwd=cwd, env=env, timeout=timeout)
    details = (result.stdout + result.stderr)[-6000:]
    require(result.returncode == 0, "AAB signature verification failed: " + details)
    require("jar verified" in details.lower(), "jarsigner did not report a verified AAB signature: " + details)
    certificate = _run([str(keytool), "-printcert", "-jarfile", str(bundle)],
                       cwd=cwd, env=env, timeout=timeout)
    certificate_details = (certificate.stdout + certificate.stderr)[-4000:]
    require(certificate.returncode == 0, "Cannot inspect AAB signer certificate: " + certificate_details)
    fingerprint = re.search(r"SHA256:\s*((?:[0-9A-Fa-f]{2}:?){32})", certificate_details)
    require(fingerprint is not None, "keytool did not expose the AAB signer SHA-256 fingerprint")
    normalized = fingerprint.group(1).replace(":", "").lower()
    return {"verified": True, "verification": "jarsigner-verify",
            "certificateSha256": normalized, "details": details}

def _verify_native_archive_entries(archive: zipfile.ZipFile, names: list[str], *, project: Path) -> dict:
    """Check every packaged native object, including third-party libraries, for 16 KiB PT_LOAD alignment."""
    checked = []
    for index, name in enumerate(names):
        temp_path = project / f".gplatform-elf-inspection-{index}.tmp"
        try:
            with archive.open(name) as stream:
                temp_path.write_bytes(stream.read())
            alignments = _elf_load_alignment(temp_path)
        finally:
            temp_path.unlink(missing_ok=True)
        require(all(value >= 16384 for value in alignments),
                f"{name} has a PT_LOAD segment below 16 KiB alignment: {alignments}")
        checked.append({"path": name, "loadSegmentAlignments": alignments})
    require(checked, "Artifact contains no native libraries to validate")
    return {"status": "passed", "pageSizeBytes": 16384, "libraries": checked}

def _required_native_names(manifest: dict, abi: str) -> list[str]:
    records = manifest.get("nativeLibraries", {}).get(abi)
    require(isinstance(records, list), f"Export manifest has no native-library inventory for ABI {abi}")
    names = []
    for record in records:
        require(isinstance(record, dict), f"Invalid native-library record for ABI {abi}")
        value = record.get("name") or record.get("path")
        require(isinstance(value, str) and value, f"Native-library record has no name/path for ABI {abi}")
        name = Path(value).name
        require(name.endswith(".so") and name.startswith("lib"),
                f"Invalid native library filename for ABI {abi}: {name}")
        names.append(name)
    require(len(names) == len(set(names)), f"Duplicate native-library names in ABI {abi} inventory")
    return names

def _verify_apk_manifest_policy(apk: Path, aapt2: Path, *, expected_package: str,
                                expected_permissions: list[str], cwd: Path, env: dict, timeout: int,
                                expected_min_sdk: int | None = None,
                                expected_target_sdk: int | None = None,
                                expected_debuggable: bool | None = None,
                                expected_profileable: bool | None = None) -> dict:
    result = _run([str(aapt2), "dump", "badging", str(apk)], cwd=cwd, env=env, timeout=timeout)
    output = result.stdout + result.stderr
    require(result.returncode == 0, "aapt2 could not inspect packaged APK manifest: " + output[-4000:])
    package_match = re.search(
        r"^package: name='([^']+)' versionCode='([0-9]+)' versionName='([^']*)'", output, re.MULTILINE)
    require(package_match is not None,
            "aapt2 did not report applicationId, versionCode and versionName")
    require(package_match.group(1) == expected_package,
            f"Packaged applicationId mismatch: expected {expected_package}, got {package_match.group(1)}")
    version_code = int(package_match.group(2))
    version_name = package_match.group(3)
    require(version_code > 0 and bool(version_name), "APK versionCode/versionName is invalid")
    min_sdk_match = re.search(r"^sdkVersion:'([0-9]+)'", output, re.MULTILINE)
    target_sdk_match = re.search(r"^targetSdkVersion:'([0-9]+)'", output, re.MULTILINE)
    require(min_sdk_match is not None and target_sdk_match is not None,
            "aapt2 did not report minSdk and targetSdk from the packaged manifest")
    min_sdk, target_sdk = int(min_sdk_match.group(1)), int(target_sdk_match.group(1))
    if expected_min_sdk is not None:
        require(min_sdk == expected_min_sdk,
                f"Packaged minSdk mismatch: expected {expected_min_sdk}, got {min_sdk}")
    if expected_target_sdk is not None:
        require(target_sdk == expected_target_sdk,
                f"Packaged targetSdk mismatch: expected {expected_target_sdk}, got {target_sdk}")
    debuggable = bool(re.search(r"^application-debuggable$", output, re.MULTILINE))
    if expected_debuggable is not None:
        require(debuggable is expected_debuggable,
                f"Packaged debuggable flag mismatch: expected {expected_debuggable}, got {debuggable}")
    profileable = None
    if expected_profileable is not None:
        profile_result = _run([str(aapt2), "dump", "xmltree", str(apk), "--file", "AndroidManifest.xml"],
                              cwd=cwd, env=env, timeout=timeout)
        profile_output = profile_result.stdout + profile_result.stderr
        require(profile_result.returncode == 0,
                "aapt2 could not inspect the packaged APK merged manifest for profileable policy: " + profile_output[-3000:])
        profileable_nodes = list(re.finditer(r"(?m)^\s*E: profileable(?:\s|$)", profile_output))
        shell_true = False
        for node in profileable_nodes:
            next_element = re.search(r"(?m)^\s*E: ", profile_output[node.end():])
            block_end = node.end() + next_element.start() if next_element else len(profile_output)
            block = profile_output[node.start():block_end]
            if re.search(r"(?m)^\s*A: android:shell(?:\([^)]*\))?=\(type 0x12\)0xffffffff\s*$", block):
                shell_true = True
                break
        profileable = shell_true
        if expected_profileable:
            require(len(profileable_nodes) == 1 and shell_true,
                    "Profile APK must contain exactly one <profileable android:shell=\"true\" /> element in the merged manifest")
        else:
            require(not profileable_nodes,
                    "Debug/Release APK must not contain a profileable element in the merged manifest")
        require(profileable is expected_profileable,
                f"Packaged profileable manifest policy mismatch: expected shell profileable={expected_profileable}, got {profileable}")
    actual_permissions = sorted(set(re.findall(
        r"^uses-permission(?:-[^:]+)?: name='([^']+)'", output, re.MULTILINE)))
    expected = sorted(set(expected_permissions))
    require(actual_permissions == expected,
            f"APK permission policy mismatch: unexpected={sorted(set(actual_permissions) - set(expected))}, "
            f"missing={sorted(set(expected) - set(actual_permissions))}")
    return {"applicationId": package_match.group(1), "versionCode": version_code,
            "versionName": version_name, "minSdk": min_sdk, "targetSdk": target_sdk,
            "debuggable": debuggable, "profileable": profileable,
            "permissions": actual_permissions, "leastPrivilegePolicy": "exact-match"}

def _discover_gradle_artifact(project: Path, *, kind: str, variant: str, abi: str | None) -> Path:
    """Resolve the artifact through AGP's public output-metadata.json, never a guessed filename."""
    output_root = project / "app/build/outputs" / ("bundle" if kind == "aab" else "apk") / variant
    metadata_path = output_root / "output-metadata.json"
    require(metadata_path.is_file(), f"AGP output metadata is missing: {metadata_path}")
    try:
        metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise BuildError(f"Cannot parse AGP output metadata {metadata_path}: {exc}") from exc
    expected_type = "AAB" if kind == "aab" else "APK"
    artifact_type = metadata.get("artifactType", {})
    require(artifact_type.get("type") == expected_type,
            f"AGP metadata artifact type mismatch: expected {expected_type}, got {artifact_type.get('type')!r}")
    require(metadata.get("variantName") == variant,
            f"AGP metadata variant mismatch: expected {variant}, got {metadata.get('variantName')!r}")
    elements = metadata.get("elements")
    require(isinstance(elements, list) and elements, "AGP output metadata has no artifact elements")
    matches = []
    for element in elements:
        if not isinstance(element, dict):
            continue
        filters = element.get("filters", [])
        abi_filters = [item.get("value") for item in filters
                       if isinstance(item, dict) and item.get("filterType") == "ABI"]
        if abi and abi_filters and abi not in abi_filters:
            continue
        if abi and abi_filters and len(abi_filters) != 1:
            continue
        output_file = element.get("outputFile")
        if not isinstance(output_file, str) or not output_file or Path(output_file).name != output_file:
            continue
        candidate = (output_root / output_file).resolve()
        if output_root.resolve() not in candidate.parents or not candidate.is_file():
            continue
        if candidate.suffix.lower() != (".aab" if kind == "aab" else ".apk"):
            continue
        matches.append(candidate)
    require(len(matches) == 1,
            f"AGP metadata resolved {len(matches)} {kind.upper()} outputs for variant={variant}, abi={abi!r}; "
            "select one explicit ABI/output instead of guessing.")
    return matches[0]


def _verify_runtime_content(archive: zipfile.ZipFile, names: set[str], runtime: dict, *,
                            module_prefix: str, native_prefix: str, required_abis: set[str]) -> dict:
    """Verify every manifest-declared game asset/document/shader/native payload in the package."""
    def verify_record(record: dict, label: str) -> dict:
        require(isinstance(record, dict), f"{label} record must be an object")
        packaged = record.get("packagedPath") or record.get("path")
        require(isinstance(packaged, str) and packaged and
                not PurePosixPath(packaged).is_absolute() and
                all(part not in ("", ".", "..") for part in PurePosixPath(packaged).parts),
                f"{label} has an unsafe or missing packagedPath")
        entry = module_prefix + packaged
        require(entry in names, f"Package is missing declared {label}: {entry}")
        digest = hashlib.sha256()
        size = 0
        with archive.open(entry) as stream:
            for block in iter(lambda: stream.read(1024 * 1024), b""):
                digest.update(block)
                size += len(block)
        expected_digest = record.get("sha256")
        require(isinstance(expected_digest, str) and re.fullmatch(r"[0-9a-f]{64}", expected_digest)
                and digest.hexdigest() == expected_digest,
                f"Packaged {label} SHA-256 mismatch: {entry}")
        if "sizeBytes" in record:
            require(record["sizeBytes"] == size, f"Packaged {label} size mismatch: {entry}")
        return {"path": entry, "sizeBytes": size, "sha256": digest.hexdigest()}

    assets = runtime.get("assets", {}).get("dependencies")
    documents = runtime.get("contentDocuments")
    shaders = runtime.get("shaderArtifacts")
    require(isinstance(assets, list) and isinstance(documents, list) and isinstance(shaders, list),
            "Runtime manifest asset/document/shader inventories are malformed")
    checked_assets = [verify_record(item, "game asset") for item in assets]
    checked_documents = [verify_record(item, "project content document") for item in documents]
    checked_shaders = [verify_record(item, "shader artifact") for item in shaders]
    native = runtime.get("nativeLibraries")
    require(isinstance(native, dict) and native, "Runtime manifest has no native library inventory")
    checked_native = []
    require(required_abis <= set(native), "Runtime manifest is missing native inventory for a requested ABI")
    for abi in sorted(required_abis):
        libraries = native[abi]
        require(isinstance(abi, str) and isinstance(libraries, list) and libraries,
                f"Runtime native inventory is invalid for ABI {abi!r}")
        for library in libraries:
            require(isinstance(library, dict), f"Invalid native library record for ABI {abi}")
            name = library.get("name")
            require(isinstance(name, str) and re.fullmatch(r"lib[A-Za-z0-9_.+-]+\.so", name),
                    f"Invalid native library name for ABI {abi}")
            entry = native_prefix + abi + "/" + name
            require(entry in names, f"Package is missing declared native library: {entry}")
            digest = hashlib.sha256(archive.read(entry)).hexdigest()
            expected = library.get("sha256")
            require(isinstance(expected, str) and digest == expected,
                    f"Packaged native library SHA-256 mismatch: {entry}")
            checked_native.append({"path": entry, "sha256": digest})
    return {"assets": len(checked_assets), "contentDocuments": len(checked_documents),
            "shaders": len(checked_shaders), "nativeLibraries": checked_native}


def _verify_release_validation_exclusion(archive: zipfile.ZipFile, names: set[str], *,
                                          kind: str, artifact: Path, aapt2: Path | None,
                                          bundletool: Path | None, java: Path | None,
                                          cwd: Path, env: dict, timeout: int) -> dict:
    """Audit the produced package itself; Gradle flags are not release evidence."""
    forbidden = []
    for entry in sorted(names):
        basename = PurePosixPath(entry).name.lower()
        if (re.fullmatch(r"libvklayer_[a-z0-9_.+-]*validation[a-z0-9_.+-]*\.so", basename)
                or basename == "libvklayer_khronos_validation.so"):
            forbidden.append(entry)
            continue
        if basename.startswith("vklayer_") and basename.endswith(".json") and "validation" in basename:
            forbidden.append(entry)
            continue
        if entry.lower().endswith(".json") and ("vklayer" in basename or "validation" in basename):
            try:
                with archive.open(entry) as stream:
                    payload = stream.read(1024 * 1024 + 1)
            except (KeyError, OSError, RuntimeError, zipfile.BadZipFile):
                forbidden.append(entry)
                continue
            require(len(payload) <= 1024 * 1024,
                    f"Release validation manifest exceeds the 1 MiB audit limit: {entry}")
            if b"VK_LAYER_KHRONOS_validation" in payload:
                forbidden.append(entry)
    require(not forbidden,
            "Release artifact contains Vulkan validation-layer payload/manifest entries: "
            + ", ".join(forbidden))
    if kind == "apk":
        require(aapt2 is not None and aapt2.is_file(),
                "aapt2 is required to audit release AndroidManifest.xml metadata")
        result = _run([str(aapt2), "dump", "xmltree", str(artifact),
                       "--file", "AndroidManifest.xml"], cwd=cwd, env=env, timeout=timeout)
        output = result.stdout + result.stderr
        require(result.returncode == 0,
                "aapt2 could not inspect release manifest metadata: " + output[-3000:])
        require("com.android.graphics.injectLayers.enable" not in output,
                "Release APK contains development-only external Vulkan layer injection metadata")
        manifest_audit = "binary-xml-inspected"
    else:
        manifest_entry = "base/manifest/AndroidManifest.xml"
        require(manifest_entry in names, "Release AAB is missing its base Android manifest")
        require(bundletool is not None and bundletool.is_file(),
                "Pinned bundletool is required to decode protobuf AAB manifests for Release validation exclusion")
        expected_version = env.get("GPLATFORM_ANDROID_BUNDLETOOL_VERSION")
        require(expected_version and re.fullmatch(r"\d+(?:\.\d+){1,3}", expected_version),
                "AAB validation audit requires a pinned GPLATFORM_ANDROID_BUNDLETOOL_VERSION")
        require(java is not None and java.is_file(),
                "Resolved JDK java executable is required to run bundletool for AAB validation audit")
        command_prefix = ([str(java), "-jar", str(bundletool)]
                          if bundletool.suffix.lower() == ".jar" else [str(bundletool)])
        version_process = _run(command_prefix + ["version"], cwd=cwd, env=env, timeout=timeout)
        version_output = (version_process.stdout + "\n" + version_process.stderr).strip()
        version_match = re.search(r"\b(\d+(?:\.\d+){1,3})\b", version_output)
        require(version_process.returncode == 0 and version_match is not None
                and version_match.group(1) == expected_version,
                f"bundletool version mismatch during AAB release audit: expected {expected_version}, got {version_output[-1000:]!r}")
        modules = sorted({PurePosixPath(name).parts[0] for name in names
                          if len(PurePosixPath(name).parts) == 3
                          and PurePosixPath(name).parts[1:] == ("manifest", "AndroidManifest.xml")})
        require("base" in modules and all(re.fullmatch(r"[A-Za-z0-9_.-]+", module) for module in modules),
                "Release AAB contains invalid or missing module manifest paths")
        android_name = "{http://schemas.android.com/apk/res/android}name"
        for module in modules:
            decoded = _run(command_prefix + ["dump", "manifest", f"--bundle={artifact}", f"--module={module}"],
                           cwd=cwd, env=env, timeout=timeout)
            output = decoded.stdout + "\n" + decoded.stderr
            require(decoded.returncode == 0,
                    f"bundletool could not decode release AAB module {module!r} manifest: " + output[-3000:])
            xml_match = re.search(r"<manifest[\s\S]*?</manifest>", output)
            require(xml_match is not None,
                    f"bundletool output did not contain a decoded manifest for AAB module {module!r}")
            try:
                root = ET.fromstring(xml_match.group(0))
            except ET.ParseError as exc:
                raise BuildError(f"Cannot parse bundletool-decoded AAB module {module!r} manifest: {exc}") from exc
            injection = [node for node in root.iter()
                         if node.tag.rsplit("}", 1)[-1] == "meta-data"
                         and node.attrib.get(android_name) == "com.android.graphics.injectLayers.enable"]
            require(not injection,
                    f"Release AAB module {module!r} contains development-only external Vulkan layer injection metadata")
        manifest_audit = "bundletool-protobuf-decoded"

    return {
        "status": "passed",
        "forbiddenLayerPayloads": [],
        "externalInjectionMetadata": "absent",
        "manifestAudit": manifest_audit,
        "artifactSha256": _sha256(artifact),
    }


def inspect_artifact(artifact: Path, *, kind: str, project: Path, manifest: dict,
                     tools: dict, env: dict, timeout: int,
                     selected_abis: list[str] | None = None,
                     expected_debuggable: bool | None = None,
                     expected_profileable: bool | None = None,
                     expected_application_id: str | None = None) -> dict:
    require(artifact.is_file() and artifact.stat().st_size > 0, f"Expected {kind.upper()} artifact is missing or empty: {artifact}")
    require(zipfile.is_zipfile(artifact), f"Build output is not a valid ZIP-based {kind.upper()} artifact")
    with zipfile.ZipFile(artifact) as archive:
        bad = archive.testzip()
        require(bad is None, f"Corrupt archive entry: {bad}")
        names = set(archive.namelist())
        if kind == "apk":
            require("AndroidManifest.xml" in names, "APK has no AndroidManifest.xml")
            aapt2 = tools.get("aapt2")
            require(aapt2 and Path(aapt2).is_file(), "Android Build Tools aapt2 is required for APK manifest policy validation")
            apk_manifest_policy = _verify_apk_manifest_policy(
                artifact, Path(aapt2), expected_package=expected_application_id or manifest["android"]["applicationId"],
                expected_permissions=manifest["android"].get("permissions", []),
                expected_min_sdk=manifest["android"].get("sdkPolicy", {}).get("minSdk"),
                expected_target_sdk=manifest["android"].get("sdkPolicy", {}).get("targetSdk"),
                expected_debuggable=expected_debuggable,
                expected_profileable=expected_profileable,
                cwd=project, env=env, timeout=timeout)
            native_paths = sorted(name for name in names if re.fullmatch(r"lib/[^/]+/[^/]+\.so", name))
            runtime_manifest = "assets/gplatform/gplatform-runtime-manifest.json"
            require(runtime_manifest in names, "APK is missing the GPlatform runtime manifest")
            dex_paths = sorted(name for name in names if re.fullmatch(r"classes(?:[2-9]|[1-9][0-9]+)?\.dex", name))
            require("classes.dex" in dex_paths, "APK is missing the primary DEX file")
            runtime = json.loads(archive.read(runtime_manifest).decode("utf-8"))
            require(runtime.get("schema") == "gplatform.android-runtime-manifest.v1",
                    "Packaged GPlatform runtime manifest schema is unsupported")
            required_abis = set(selected_abis or manifest["android"]["abis"])
            content_report = _verify_runtime_content(
                archive, names, runtime, module_prefix="assets/gplatform/", native_prefix="lib/",
                required_abis=required_abis)
            package = manifest["android"]["applicationId"]
            require(runtime.get("android", {}).get("applicationId") == package, "Packaged runtime applicationId mismatch")
            actual_abis = {name.split("/")[1] for name in native_paths}
            require(actual_abis == required_abis,
                    f"APK native ABI payload mismatch: expected={sorted(required_abis)}, actual={sorted(actual_abis)}")
            for abi in required_abis:
                require(f"lib/{abi}/libgplatform_android_game.so" in names,
                        f"APK is missing GameActivity host library for {abi}")
                for library in _required_native_names(manifest, abi):
                    require(f"lib/{abi}/{library}" in names,
                            f"APK is missing declared native library {library} for {abi}")
            elf_report = _verify_native_archive_entries(archive, native_paths, project=project)
            validation_exclusion = (_verify_release_validation_exclusion(
                archive, names, kind=kind, artifact=artifact, aapt2=Path(aapt2),
                bundletool=Path(env["GPLATFORM_ANDROID_BUNDLETOOL"]).expanduser().resolve()
                    if env.get("GPLATFORM_ANDROID_BUNDLETOOL") else None,
                java=Path(tools["java"]) if tools.get("java") else None,
                cwd=project, env=env, timeout=timeout) if expected_debuggable is False and expected_profileable is not True else None)
        else:
            require("base/manifest/AndroidManifest.xml" in names, "AAB has no base module manifest")
            runtime_manifest = "base/assets/gplatform/gplatform-runtime-manifest.json"
            require(runtime_manifest in names, "AAB is missing the GPlatform runtime manifest")
            runtime = json.loads(archive.read(runtime_manifest).decode("utf-8"))
            require(runtime.get("schema") == "gplatform.android-runtime-manifest.v1",
                    "Packaged GPlatform runtime manifest schema is unsupported")
            required_abis = set(selected_abis or manifest["android"]["abis"])
            content_report = _verify_runtime_content(
                archive, names, runtime, module_prefix="base/assets/gplatform/", native_prefix="base/lib/",
                required_abis=required_abis)
            dex_paths = sorted(name for name in names
                               if re.fullmatch(r"base/dex/classes(?:[2-9]|[1-9][0-9]+)?\.dex", name))
            require("base/dex/classes.dex" in dex_paths, "AAB is missing the primary base-module DEX file")
            native_paths = sorted(name for name in names if re.fullmatch(r"base/lib/[^/]+/[^/]+\.so", name))
            actual_abis = {name.split("/")[2] for name in native_paths}
            require(actual_abis == required_abis,
                    f"AAB native ABI payload mismatch: expected={sorted(required_abis)}, actual={sorted(actual_abis)}")
            for abi in required_abis:
                require(f"base/lib/{abi}/libgplatform_android_game.so" in names,
                        f"AAB is missing GameActivity host library for {abi}")
                for library in _required_native_names(manifest, abi):
                    require(f"base/lib/{abi}/{library}" in names,
                            f"AAB is missing declared native library {library} for {abi}")
            elf_report = _verify_native_archive_entries(archive, native_paths, project=project)
            validation_exclusion = (_verify_release_validation_exclusion(
                archive, names, kind=kind, artifact=artifact, aapt2=None,
                bundletool=Path(env["GPLATFORM_ANDROID_BUNDLETOOL"]).expanduser().resolve()
                    if env.get("GPLATFORM_ANDROID_BUNDLETOOL") else None,
                java=Path(tools["java"]) if tools.get("java") else None,
                cwd=project, env=env, timeout=timeout) if expected_debuggable is False and expected_profileable is not True else None)
    result = {"path": str(artifact.resolve()), "kind": kind, "sizeBytes": artifact.stat().st_size,
              "sha256": _sha256(artifact), "archiveIntegrity": "passed",
              "nativeLibraryCount": len(native_paths), "abis": sorted(required_abis),
              "dexFiles": dex_paths, "contentIntegrity": content_report,
              "nativePageSizeCompatibility": elf_report}
    if kind == "apk":
        result["manifestPolicy"] = apk_manifest_policy
    if validation_exclusion is not None:
        result["vulkanValidationReleaseExclusion"] = validation_exclusion
    if kind == "aab":
        jarsigner = tools.get("jarsigner")
        require(jarsigner and Path(jarsigner).is_file(), "JDK jarsigner is required to verify AAB signatures")
        keytool = tools.get("keytool")
        require(keytool and Path(keytool).is_file(), "JDK keytool is required to inspect AAB signer certificates")
        result["signature"] = _verify_bundle_signature(artifact, Path(jarsigner), Path(keytool),
                                                       cwd=project, env=env, timeout=timeout)
    if kind == "apk":
        apksigner = tools.get("apksigner")
        require(apksigner and Path(apksigner).is_file(), "Build Tools apksigner is required to verify APK signatures")
        result["signature"] = _verify_signature(artifact, Path(apksigner), cwd=project, env=env, timeout=timeout, java=Path(tools["java"]) if tools.get("java") else None)
        zipalign = tools.get("zipalign")
        require(zipalign and Path(zipalign).is_file(), "Build Tools zipalign is required to verify APK alignment")
        aligned = _run([str(zipalign), "-c", "-P", "16", "-v", "4", str(artifact)],
                       cwd=project, env=env, timeout=timeout)
        require(aligned.returncode == 0, "APK zip alignment verification failed: " + (aligned.stdout + aligned.stderr)[-4000:])
        result["zipAlignment"] = "16KiB-verified"
    return result

def _build_and_verify_aab_apk_set(bundle: Path, *, project: Path, manifest: dict,
                                   tools: dict, env: dict, timeout: int,
                                   variant: str) -> dict:
    """Use an explicitly configured bundletool to materialize and inspect a universal APK set."""
    bundletool = env.get("GPLATFORM_ANDROID_BUNDLETOOL")
    require(bundletool, "AAB verification requires GPLATFORM_ANDROID_BUNDLETOOL pointing to the approved bundletool JAR or executable")
    bundletool_path = Path(bundletool).expanduser().resolve()
    require(bundletool_path.is_file(), f"Configured bundletool does not exist: {bundletool_path}")
    expected_version = env.get("GPLATFORM_ANDROID_BUNDLETOOL_VERSION")
        require(expected_version and re.fullmatch(r"\d+(?:\.\d+){1,3}", expected_version),
            "AAB verification requires GPLATFORM_ANDROID_BUNDLETOOL_VERSION pinned to the approved bundletool version")
    java = tools.get("java")
    require(java and Path(java).is_file(), "AAB APK-set generation requires the resolved JDK java executable")
    command_prefix = ([str(java), "-jar", str(bundletool_path)]
                      if bundletool_path.suffix.lower() == ".jar" else [str(bundletool_path)])
    version_process = _run(command_prefix + ["version"], cwd=project, env=env, timeout=timeout)
        version_output = (version_process.stdout + "\n" + version_process.stderr).strip()
        version_match = re.search(r"\b(\d+(?:\.\d+){1,3})\b", version_output)
    require(version_process.returncode == 0 and version_match is not None
            and version_match.group(1) == expected_version,
            f"bundletool version mismatch: expected {expected_version}, detected {version_output[-1000:]!r}")
    report_dir = project / "build-report" / "bundle-apks"
    report_dir.mkdir(parents=True, exist_ok=True)
    apks_path = report_dir / (bundle.stem + ".apks")
    command = command_prefix + ["build-apks", f"--bundle={bundle}", f"--output={apks_path}",
                                "--mode=universal", "--overwrite"]
    process = _run(command, cwd=project, env=env, timeout=timeout)
    details = (process.stdout + process.stderr)[-8000:]
    require(process.returncode == 0, "bundletool failed to generate APK set: " + details)
    require(apks_path.is_file() and zipfile.is_zipfile(apks_path),
            "bundletool did not produce a valid .apks archive")
    with zipfile.ZipFile(apks_path) as archive:
        bad = archive.testzip()
        require(bad is None, f"Corrupt bundletool APK-set entry: {bad}")
        universal = [name for name in archive.namelist()
                     if name == "universal.apk" or name.endswith("/universal.apk")]
        require(len(universal) == 1, f"Expected exactly one universal.apk in APK set; found {len(universal)}")
        apk_bytes = archive.read(universal[0])
    apk_path = report_dir / (bundle.stem + "-universal.apk")
    apk_path.write_bytes(apk_bytes)
    apk_report = inspect_artifact(
        apk_path, kind="apk", project=project, manifest=manifest,
        tools=tools, env=env, timeout=timeout,
        expected_debuggable=_variant_requires_debuggable(variant),
        expected_profileable=_variant_requires_profileable(variant),
        expected_application_id=_variant_application_id(manifest["android"]["applicationId"], variant))
    return {
        "status": "generated-and-verified",
        "bundletool": {"path": str(bundletool_path), "version": version_match.group(1)},
        "apkSet": {"path": str(apks_path.resolve()), "sizeBytes": apks_path.stat().st_size,
                   "sha256": _sha256(apks_path)},
        "universalApk": apk_report,
        "installation": "not-run",
        "diagnostic": "The universal APK was structurally inspected, signature-verified and zipalign-checked; device installation and runtime smoke testing remain separate gates."
    }


def _variant_requires_debuggable(variant: str) -> bool:
    return variant == "debug"


def _variant_requires_profileable(variant: str) -> bool:
    return variant == "profile"


def _variant_application_id(base_application_id: str, variant: str) -> str:
    if variant not in ("debug", "profile", "release"):
        raise BuildError("InvalidBuildVariant", f"Unsupported Android build variant: {variant}")
    suffix = ".debug" if variant == "debug" else ".profile" if variant == "profile" else ""
    return base_application_id + suffix


def build(project_dir: Path, *, variant: str = "debug", kind: str = "apk",
          timeout: int = 1800, abi: str | None = None) -> dict:
    project = project_dir.resolve(strict=True)
    require(project.is_dir(), "project-dir must be a directory")
    manifest_path = project / "gplatform-export-manifest.json"
    require(manifest_path.is_file(), "Generated export manifest is missing")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    require(manifest.get("schema") == "gplatform.android-export.v1", "Unsupported GPlatform export manifest")
    require(variant in ("debug", "profile", "release"), "variant must be debug, profile or release")
    require(kind in ("apk", "aab"), "kind must be apk or aab")
    if kind == "aab":
        require(variant == "release", "AAB generation is supported only for the release variant")
    if variant == "debug":
        require(manifest["build"]["signingPolicy"] == "debug", "Debug build requires debug signing policy")
    if variant in ("profile", "release"):
        require(isinstance(manifest.get("sourceRevision"), str) and re.fullmatch(r"[0-9a-fA-F]{40}|[0-9a-fA-F]{64}", manifest["sourceRevision"]),
                "Profile and Release manifests must include the exact sourceRevision used to produce the artifact")
        require(manifest["build"]["signingPolicy"] == "external",
                "Release publication requires an external release keystore; debug or unsigned signing is forbidden")
        expected_certificate = manifest["build"].get("expectedSigningCertificateSha256")
        require(isinstance(expected_certificate, str) and re.fullmatch(r"[0-9a-fA-F]{64}", expected_certificate),
                "Release manifest must pin build.expectedSigningCertificateSha256 to the approved 64-character SHA-256 certificate fingerprint")
    if variant == "release" and manifest["build"]["signingPolicy"] == "external":
        required = ("GPLATFORM_ANDROID_KEYSTORE", "GPLATFORM_ANDROID_KEYSTORE_PASSWORD",
                    "GPLATFORM_ANDROID_KEY_ALIAS", "GPLATFORM_ANDROID_KEY_PASSWORD")
        missing = [key for key in required if not os.environ.get(key)]
        require(not missing, "External release signing variables are missing: " + ", ".join(missing))
        require(Path(os.environ["GPLATFORM_ANDROID_KEYSTORE"]).is_file(), "External keystore file does not exist")
    allowed_abis = set(manifest["android"]["abis"])
    require(abi is None or abi in allowed_abis, f"ABI {abi!r} is not present in export manifest")
    resolver = resolve_toolchain(project_dir=project)
    require(resolver.get("ready") is True, "Android CLI toolchain is not ready: " +
            "; ".join(x.get("remediation", x.get("name", "unknown")) for x in resolver.get("components", [])
                      if x.get("required") and x.get("status") != "compatible"))
    wrapper = project / ("gradlew.bat" if os.name == "nt" else "gradlew")
    require(wrapper.is_file(), "Gradle Wrapper launcher is missing; global Gradle is never used")
    if os.name != "nt":
        require(os.access(wrapper, os.X_OK), "gradlew is not executable; restore its executable bit")
    components = {item["name"]: item for item in resolver.get("components", [])}
    jdk = components.get("gradle-jdk", {}).get("resolvedPath")
    sdk = resolver.get("androidSdk", {}).get("resolvedPath")
    require(jdk and Path(jdk).is_dir(), "Resolved CLI JDK path is missing")
    require(sdk and Path(sdk).is_dir(), "Resolved Android SDK path is missing")
    env = os.environ.copy()
    env["JAVA_HOME"] = jdk
    env["ANDROID_SDK_ROOT"] = sdk
    env["ANDROID_HOME"] = sdk
    env.pop("GRADLE_OPTS", None)
    task = (":app:bundle" if kind == "aab" else ":app:assemble") + variant.capitalize()
    command = [str(wrapper), task, "--no-daemon", "--stacktrace", "--console=plain"]
    if abi:
        command.append(f"-Pandroid.injected.build.abi={abi}")
    report_dir = project / "build-report"
    report_dir.mkdir(exist_ok=True)
    log_path = report_dir / f"gradle-{variant}-{kind}.log"
    started = time.time()
    version_command = [str(wrapper), "--version", "--console=plain"]
    version_process = _run(version_command, cwd=project, env=env, timeout=timeout)
    version_output = version_process.stdout + "\n" + version_process.stderr
    require(version_process.returncode == 0,
            "Gradle Wrapper --version failed before the build: " + version_output[-8000:])
    gradle_jvm = _gradle_jvm_metadata(
        version_output, int(resolver["buildPolicy"]["jdk"]["runtimeMajor"]))
    process = _run(command, cwd=project, env=env, timeout=timeout)
    log_path.write_text("$ " + " ".join(version_command) + "\n\n[Gradle JVM preflight]\n" +
                        version_output + "\n\n$ " + " ".join(command) +
                        "\n\n[stdout]\n" + process.stdout +
                        "\n[stderr]\n" + process.stderr, encoding="utf-8")
    require(process.returncode == 0, f"Gradle task failed ({process.returncode}); full output: {log_path}\n" +
            (process.stderr or process.stdout)[-8000:])
    artifact_path = _discover_gradle_artifact(project, kind=kind, variant=variant, abi=abi)
    build_tools_component = components.get("android-sdk-build-tools", {})
    build_tools = build_tools_component.get("resolvedPath")
    require(build_tools, "Resolved Android Build Tools path is missing")
    executable_paths = build_tools_component.get("executablePaths", {})
    tools = {name: executable_paths.get(name) for name in ("apksigner", "zipalign", "aapt2")}
    require(all(tools.values()), "Resolved Android Build Tools executable paths are incomplete")
    tools["jarsigner"] = str(Path(jdk) / "bin" / ("jarsigner.exe" if os.name == "nt" else "jarsigner"))
    tools["keytool"] = str(Path(jdk) / "bin" / ("keytool.exe" if os.name == "nt" else "keytool"))
    tools["java"] = str(Path(jdk) / "bin" / ("java.exe" if os.name == "nt" else "java"))
    artifact_report = inspect_artifact(artifact_path, kind=kind, project=project, manifest=manifest,
                                       tools=tools, env=env, timeout=timeout,
                                       selected_abis=[abi] if abi else None,
                                       expected_debuggable=_variant_requires_debuggable(variant),
                                       expected_profileable=_variant_requires_profileable(variant),
                                       expected_application_id=_variant_application_id(
                                           manifest["android"]["applicationId"], variant))
    if variant == "release":
        expected = manifest["build"]["expectedSigningCertificateSha256"].lower()
        actual = artifact_report.get("signature", {}).get("certificateSha256")
        require(actual == expected,
                "Release signing certificate mismatch: artifact signer does not match the pinned expected SHA-256 certificate")
        artifact_report["signature"]["approvedCertificatePin"] = "matched"
    if kind == "aab":
        artifact_report["apkSet"] = _build_and_verify_aab_apk_set(
            artifact_path, project=project, manifest=manifest, tools=tools, env=env,
            timeout=timeout, variant=variant)
    symbols_root = project / "app/build/outputs/native-debug-symbols" / variant
    symbol_archives = sorted(symbols_root.rglob("*.zip")) if symbols_root.is_dir() else []
    if variant == "release":
        require(len(symbol_archives) == 1,
                f"Release native debug-symbol archive must exist exactly once under {symbols_root}; found {len(symbol_archives)}")
        require(zipfile.is_zipfile(symbol_archives[0]),
                f"Release native debug-symbol archive is not a valid ZIP: {symbol_archives[0]}")
        with zipfile.ZipFile(symbol_archives[0]) as symbols_zip:
            require(symbols_zip.testzip() is None, "Release native debug-symbol archive is corrupt")
    require(variant != "release" or len(symbol_archives) == 1,
            "Release symbol manifest requires exactly one AGP FULL native-symbol archive")
    native_symbol_report = _write_native_symbol_manifest(
        project, report_dir, artifact_report, manifest, variant,
        symbol_archives[0] if variant == "release" else None,
        [abi] if abi else list(manifest["android"]["abis"]),
        {name: resolver["buildPolicy"][name]["version"]
         for name in ("agp", "gradle", "jdk", "ndk", "cmake")})
    symbols_report = {
        "status": "archive-found" if symbol_archives else
                  ("symbols-from-staged-unstripped-libraries" if variant in ("debug", "profile") else "missing"),
        "symbolManifest": native_symbol_report,
        "archives": [{"path": str(item.resolve()), "sizeBytes": item.stat().st_size,
                      "sha256": _sha256(item)} for item in symbol_archives],
        "mustRemainPairedWithArtifactSha256": artifact_report["sha256"],
        "sourceRevision": manifest.get("sourceRevision"),
        "exportId": manifest["exportId"]
    }
    build_id = hashlib.sha256(
        f"{manifest['exportId']}:{manifest.get('sourceRevision', 'unversioned')}:{artifact_report['sha256']}".encode("utf-8")
    ).hexdigest()[:24]
    lldb_client = _component(resolver, "android-lldb")
    lldb_server = _component(resolver, "android-lldb-server")
    adb_component = _component(resolver, "android-platform-tools")
    debugger_report = {
        "hostLldb": {"status": lldb_client.get("status", "missing"),
                     "resolvedPath": lldb_client.get("resolvedPath"),
                     "diagnosticCode": lldb_client.get("diagnosticCode")},
        "deviceLldbServer": {"status": lldb_server.get("status", "missing"),
                             "serverPathsByAbi": lldb_server.get("serverPathsByAbi", {}),
                             "diagnosticCode": lldb_server.get("diagnosticCode")},
        "adb": {"status": adb_component.get("status", "missing"),
                "resolvedPath": adb_component.get("resolvedPath")},
        "hostDebuggerReady": lldb_client.get("status") == "compatible",
        "perAbiDebuggerTransportReady": lldb_server.get("status") == "compatible",
        "deviceAttached": "not-checked",
        "nativeAttach": "not-run",
        "sourceLevelBreakpoint": "not-run",
        "symbols": native_symbol_report["status"]
    }
    result = {"schema": "gplatform.android-build-report.v1", "status": "verified",
              "buildId": build_id, "sourceRevision": manifest.get("sourceRevision"),
              "exportId": manifest["exportId"], "variant": variant, "artifactKind": kind,
              "gradleTask": task, "command": command, "durationSeconds": round(time.time() - started, 3),
              "gradleJvm": gradle_jvm,
              "gradleLog": str(log_path), "toolchainReport": resolver,
              "artifact": artifact_report, "nativeSymbols": symbols_report,
              "debugger": debugger_report,
              "deviceRuntimeTested": False,
              "releaseGate": {"artifactChecks": "passed", "deviceSmokeTest": "not-run",
                              "publicationReady": False},
              "deviceRuntimeDiagnostic": "Artifact checks do not prove installation or a rendered gameplay frame on a device/emulator; publication remains blocked until device smoke tests pass."}
    (report_dir / f"android-{variant}-{kind}-report.json").write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return result

def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Build and verify a generated GPlatform Android project using its Gradle Wrapper.")
    parser.add_argument("--project-dir", required=True, type=Path)
    parser.add_argument("--variant", choices=("debug", "profile", "release"), default="debug")
    parser.add_argument("--artifact", choices=("apk", "aab"), default="apk")
    parser.add_argument("--abi", help="Optional ABI already declared in export-manifest.json")
    parser.add_argument("--timeout", type=int, default=1800)
    args = parser.parse_args(argv)
    try:
        require(args.timeout > 0, "timeout must be positive")
        print(json.dumps(build(args.project_dir, variant=args.variant, kind=args.artifact,
                               timeout=args.timeout, abi=args.abi), indent=2, ensure_ascii=False))
        return 0
    except (BuildError, ToolchainError, OSError, ValueError, KeyError, json.JSONDecodeError) as exc:
        print(json.dumps({"schema": "gplatform.android-build-report.v1", "status": "failed",
                          "error": str(exc)}, ensure_ascii=False), file=sys.stderr)
        return 2

if __name__ == "__main__":
    raise SystemExit(main())
