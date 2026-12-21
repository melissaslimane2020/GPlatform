#!/usr/bin/env python3
"""Compose Android-specific export metadata from Level 2's generic project export manifest."""
from __future__ import annotations
import argparse
import hashlib
import json
import os
import re
import tempfile
from pathlib import Path, PurePosixPath
from gplatform_android_schema import validate_instance

SCHEMA = "gplatform.android-export.v1"
PROJECT_SCHEMA = "gplatform.export-manifest.v1"


class ComposeError(RuntimeError):
    pass


def require(condition, message):
    if not condition:
        raise ComposeError(message)


def workspace_relative(workspace: Path, candidate: Path, label: str) -> str:
    base = workspace.resolve(strict=True)
    path = candidate.resolve(strict=True)
    require(path.is_dir(), f"{label} must be a directory")
    require(base in path.parents, f"{label} must be inside the Android export workspace")
    return PurePosixPath(path.relative_to(base).as_posix()).as_posix()


def compose(project_manifest_path: Path, profile_path: Path, asset_root: Path, output_path: Path) -> dict:
    project_manifest_path = project_manifest_path.resolve(strict=True)
    profile_path = profile_path.resolve(strict=True)
    project = json.loads(project_manifest_path.read_text(encoding="utf-8"))
    profile = json.loads(profile_path.read_text(encoding="utf-8"))
    validate_instance(profile, "gplatform-android-profile.v1.schema.json", "Android export profile")
    require(profile.get("schema") == "gplatform.android-profile.v1", "Android profile schema must be gplatform.android-profile.v1")
    require(project.get("schema") == PROJECT_SCHEMA, f"Level 2 project manifest must use {PROJECT_SCHEMA}")
    require(isinstance(project.get("dependencies"), list), "Level 2 manifest dependencies array is missing")
    for key in ("projectId", "projectName"):
        require(isinstance(project.get(key), str) and project[key], f"Level 2 manifest {key} is missing")
    for key in ("exportId", "projectVersion", "entrySceneId", "runtime", "renderer", "android", "build", "nativeLibraries", "shaderArtifacts", "integration", "nativeArtifactsRoot", "shaderArtifactsRoot"):
        require(key in profile, f"Android profile field {key} is required")
    if profile["build"].get("variant") in ("profile", "release"):
        require(isinstance(profile.get("sourceRevision"), str) and re.fullmatch(r"[0-9a-fA-F]{40}|[0-9a-fA-F]{64}", profile["sourceRevision"]),
                "Profile and Release Android exports must include the exact sourceRevision")
        require(isinstance(profile["build"].get("expectedSigningCertificateSha256"), str) and
                re.fullmatch(r"[0-9a-fA-F]{64}", profile["build"]["expectedSigningCertificateSha256"]),
                "Release Android profile must pin expectedSigningCertificateSha256")
    workspace = output_path.parent.resolve(strict=True)
    native_root = (profile_path.parent / profile["nativeArtifactsRoot"]).resolve(strict=True)
    shader_build = profile.get("shaderBuild")
    if shader_build is not None:
        require(isinstance(shader_build, dict) and isinstance(shader_build.get("report"), str) and
                isinstance(shader_build.get("artifactRoot"), str),
                "shaderBuild must provide relative report and artifactRoot paths")

        def resolve_workspace_file(value, label, directory=False):
            rel = PurePosixPath(value.replace(chr(92), "/"))
            require(not rel.is_absolute() and all(part not in ("", ".", "..") for part in rel.parts),
                    f"{label} must be a safe relative path")
            resolved = (profile_path.parent / Path(*rel.parts)).resolve(strict=True)
            require(workspace in resolved.parents, f"{label} must remain inside the Android export workspace")
            require(resolved.is_dir() if directory else resolved.is_file(), f"{label} has the wrong filesystem type")
            return resolved

        shader_report_path = resolve_workspace_file(shader_build["report"], "shaderBuild.report")
        shader_root = resolve_workspace_file(shader_build["artifactRoot"], "shaderBuild.artifactRoot", directory=True)
        shader_report = json.loads(shader_report_path.read_text(encoding="utf-8"))
        backend = profile["renderer"].get("backend")
        if backend == "vulkan":
            require(shader_report.get("schema") == "gplatform.android-shader-artifacts.v1" and
                    shader_report.get("status") == "validated",
                    "Vulkan shader report must be a validated gplatform.android-shader-artifacts.v1 report")
            expected_ndk = profile["android"].get("toolchain", {}).get("ndk")
            require(shader_report.get("ndkRevision") == expected_ndk,
                    "Shader build NDK revision differs from the Android export profile")
            target = shader_report.get("targetEnvironment")
            spirv_version = shader_report.get("spirvVersion")
            require(target in ("vulkan1.0", "vulkan1.1", "vulkan1.2", "vulkan1.3") and
                    spirv_version in ("spv1.0", "spv1.3", "spv1.4", "spv1.5", "spv1.6"),
                    "Vulkan shader report has an unsupported target")
        elif backend == "opengles":
            require(shader_report.get("schema") == "gplatform.android-gles-shader-artifacts.v1" and
                    shader_report.get("status") == "source-prepared",
                    "GLES shader report must be source-prepared by the GLSL ES pipeline")
            require(shader_report.get("targetEnvironment") == "opengles3.0" and
                    shader_report.get("language") == "glsl-es" and
                    shader_report.get("validationLevel") == "source-policy-only" and
                    shader_report.get("runtimeCompilationRequired") is True,
                    "GLES shader report must declare the GLES 3.0 source-only/runtime-compile contract")
            target = "opengles3.0"
            spirv_version = None
        else:
            raise ValueError(f"Unsupported renderer backend for shader cooking: {backend}")

        if profile["build"].get("variant") in ("profile", "release"):
            require(isinstance(shader_report.get("sourceRevision"), str) and
                    shader_report["sourceRevision"].lower() == profile.get("sourceRevision", "").lower(),
                    "Profile/Release shader build sourceRevision must match the Android export profile")

        artifacts = shader_report.get("artifacts")
        require(isinstance(artifacts, list) and artifacts,
                "Shader build report contains no shader artifacts")
        seen_shader_ids = set()
        for artifact in artifacts:
            require(isinstance(artifact, dict), "Shader build artifact must be an object")
            shader_id = artifact.get("id")
            require(isinstance(shader_id, str) and re.fullmatch(r"[A-Za-z0-9_.-]+", shader_id) and
                    shader_id.casefold() not in seen_shader_ids,
                    "Shader build report contains an invalid or duplicate shader ID")
            seen_shader_ids.add(shader_id.casefold())
            relative_path = artifact.get("path")
            normalized = PurePosixPath(relative_path.replace(chr(92), "/")) if isinstance(relative_path, str) else PurePosixPath("")
            require(isinstance(relative_path, str) and relative_path and not normalized.is_absolute() and
                    all(part not in ("", ".", "..") for part in normalized.parts),
                    f"Unsafe shader artifact path for {shader_id}")
            artifact_path = (shader_root / Path(*normalized.parts)).resolve(strict=True)
            expected_suffix = ".spv" if backend == "vulkan" else ".glsl"
            require(shader_root in artifact_path.parents and artifact_path.is_file() and
                    artifact_path.suffix.casefold() == expected_suffix,
                    f"{backend} shader artifact escapes its root or has an invalid file type: {relative_path}")
            require(hashlib.sha256(artifact_path.read_bytes()).hexdigest() == artifact.get("sha256") and
                    artifact_path.stat().st_size == artifact.get("sizeBytes"),
                    f"Shader artifact hash/size mismatch: {relative_path}")
            require(artifact.get("backend") == backend and artifact.get("target") == target and
                    artifact.get("targetEnvironment") == target,
                    f"Shader target metadata mismatch: {shader_id}")
            for key in ("sourceHash", "buildKey"):
                require(isinstance(artifact.get(key), str) and re.fullmatch(r"[0-9a-f]{64}", artifact[key]),
                        f"Shader artifact {shader_id} is missing a valid {key}")
            require(isinstance(artifact.get("requiredCapabilities"), list) and
                    all(isinstance(x, str) and x for x in artifact["requiredCapabilities"]),
                    f"Shader artifact {shader_id} is missing requiredCapabilities")
            if backend == "vulkan":
                for key in ("compilerBinarySha256", "validatorBinarySha256", "reflectorBinarySha256",
                            "interfaceHash", "interfaceContractSha256"):
                    require(isinstance(artifact.get(key), str) and re.fullmatch(r"[0-9a-f]{64}", artifact[key]),
                            f"Vulkan shader artifact {shader_id} is missing a valid {key}")
                require(artifact.get("interfaceContractSchema") == "gplatform.shader-interface-contract.v1" and
                        isinstance(artifact.get("engineShaderAbiVersion"), str) and
                        bool(artifact["engineShaderAbiVersion"]) and
                        artifact.get("spirvVersion") == spirv_version and
                        isinstance(artifact.get("reflection"), dict),
                        f"Vulkan shader artifact {shader_id} is missing Level 5 ABI/SPIR-V/reflection metadata")
            else:
                require(artifact.get("language") == "glsl-es" and
                        artifact.get("languageVersion") == "300 es" and
                        artifact.get("stage") in ("vert", "frag") and
                        artifact.get("entryPoint") == "main" and
                        artifact.get("validationLevel") == "source-policy-only" and
                        artifact.get("runtimeCompilationRequired") is True,
                        f"GLES shader artifact {shader_id} has an invalid source/runtime compilation contract")
                dependencies = artifact.get("dependencyHashes")
                require(isinstance(dependencies, dict) and
                        all(isinstance(k, str) and isinstance(v, str) and re.fullmatch(r"[0-9a-f]{64}", v)
                            for k, v in dependencies.items()),
                        f"GLES shader artifact {shader_id} has invalid dependency hashes")
                for dependency_path in dependencies:
                    dep = PurePosixPath(dependency_path.replace(chr(92), "/"))
                    require(not dep.is_absolute() and all(part not in ("", ".", "..") for part in dep.parts),
                            f"GLES shader artifact {shader_id} has an unsafe dependency path")

        profile["shaderArtifacts"] = artifacts
        profile["shaderArtifactsRoot"] = os.path.relpath(shader_root, profile_path.parent).replace(chr(92), "/")
    native_libraries = profile["nativeLibraries"]
    native_build = profile.get("nativeBuild")
    if native_build is not None:
        require(isinstance(native_build, dict) and native_build.get("enabled") is True,
                "nativeBuild must be an explicit enabled object when supplied")
        manifest_name = native_build.get("manifest", "gplatform-native-build-manifest.json")
        require(isinstance(manifest_name, str) and manifest_name and
                not PurePosixPath(manifest_name.replace("\\", "/")).is_absolute() and
                all(part not in ("", ".", "..") for part in PurePosixPath(manifest_name.replace("\\", "/")).parts),
                "nativeBuild.manifest must be a safe relative path inside nativeArtifactsRoot")
        native_build_path = (native_root / Path(*PurePosixPath(manifest_name.replace("\\", "/")).parts)).resolve(strict=True)
        require(native_root in native_build_path.parents and native_build_path.is_file(),
                "CMake native build manifest must remain inside nativeArtifactsRoot")
        native_build_report = json.loads(native_build_path.read_text(encoding="utf-8"))
        require(native_build_report.get("schema") == "gplatform.android-native-build.v1" and
                native_build_report.get("status") == "built",
                "CMake native build manifest has an unsupported schema or failed status")
        require(isinstance(native_build_report.get("sourceRevision"), str) and
                re.fullmatch(r"[0-9a-f]{40}", native_build_report["sourceRevision"]) is not None,
                "CMake native build manifest must pin a full lowercase Git source revision")
        require(native_build_report.get("abis") == profile["android"].get("abis"),
                "CMake native build ABI list must exactly match the Android export profile")
        require(native_build_report.get("variant") == profile["build"].get("variant"),
                "CMake native build variant differs from the Android export profile")
        require(native_build_report.get("minSdk") == profile["android"].get("sdkPolicy", {}).get("minSdk"),
                "CMake native build minSdk differs from the Android export profile")
        toolchain = profile["android"].get("toolchain", {})
        require(native_build_report.get("toolchain", {}).get("ndk") == toolchain.get("ndk") and
                native_build_report.get("toolchain", {}).get("cmake") == toolchain.get("cmake"),
                "CMake native build toolchain differs from the Android export profile")
        if profile.get("sourceRevision"):
            require(native_build_report.get("sourceRevision") == profile["sourceRevision"],
                    "CMake native build sourceRevision differs from the release/export profile")
        require(isinstance(native_libraries, dict), "nativeLibraries must be an ABI-keyed object")
        merged_libraries = {}
        generated_ids = {"renderer": set(), "audio": set()}
        for abi in profile["android"]["abis"]:
            require(isinstance(native_libraries.get(abi), list), f"nativeLibraries.{abi} must be an array")
            generated = native_build_report.get("nativeLibraries", {}).get(abi)
            require(isinstance(generated, list), f"CMake build manifest has no native artifacts for {abi}")
            roles = {item.get("role") for item in generated if isinstance(item, dict)}
            require(roles == {"renderer", "audio"} and len(generated) == 2,
                    f"CMake must provide exactly one renderer and one audio library for {abi}")
            verified = []
            for item in generated:
                require(isinstance(item, dict) and item.get("ownerLevel") == {"renderer": 5, "audio": 7}.get(item.get("role")) and
                        isinstance(item.get("artifactId"), str) and
                        re.fullmatch(r"[A-Za-z0-9_.-]+", item["artifactId"]) is not None and
                        isinstance(item.get("name"), str) and re.fullmatch(r"lib[A-Za-z0-9_.+-]+\.so", item["name"]) is not None,
                        f"Invalid CMake artifact identity/ownership for {abi}")
                relative_path = item.get("path")
                require(isinstance(relative_path, str) and relative_path and
                        not PurePosixPath(relative_path.replace("\\", "/")).is_absolute() and
                        all(part not in ("", ".", "..") for part in PurePosixPath(relative_path.replace("\\", "/")).parts),
                        f"Unsafe CMake artifact path for {abi}")
                artifact_path = (native_root / Path(*PurePosixPath(relative_path.replace("\\", "/")).parts)).resolve(strict=True)
                require(native_root in artifact_path.parents and artifact_path.is_file(),
                        f"CMake artifact escapes nativeArtifactsRoot for {abi}")
                digest = hashlib.sha256(artifact_path.read_bytes()).hexdigest()
                require(digest == item.get("sha256") and artifact_path.stat().st_size == item.get("sizeBytes"),
                        f"CMake artifact hash/size mismatch for {abi}: {relative_path}")
                verified.append(item)
                generated_ids[item["role"]].add(item["artifactId"])
            retained = [item for item in native_libraries[abi] if item.get("role") not in ("renderer", "audio")]
            merged_libraries[abi] = retained + verified
        require(len(generated_ids["renderer"]) == 1 and len(generated_ids["audio"]) == 1,
                "CMake renderer/audio artifact IDs must be stable across all ABIs")
        native_libraries = merged_libraries
        profile["integration"]["level5"]["rendererArtifactIds"] = sorted(generated_ids["renderer"])
        profile["integration"]["level7"]["audioArtifactIds"] = sorted(generated_ids["audio"])
    asset_root = asset_root.resolve(strict=True)
    project_file = asset_root / "Project.gproj"
    require(project_file.is_file(), "extracted Level 2 package is missing Project.gproj")
    embedded_manifest_path = asset_root / "GPlatformExportManifest.json"
    require(embedded_manifest_path.is_file(), "extracted package is missing its embedded GPlatformExportManifest.json")
    embedded_manifest = json.loads(embedded_manifest_path.read_text(encoding="utf-8"))
    require(embedded_manifest == project, "external ProjectExportService sidecar does not match the package's embedded manifest")
    content_documents = []
    def add_document(path: Path, kind: str):
        resolved = path.resolve(strict=True)
        require(asset_root in resolved.parents and resolved.is_file(), f"project content document escapes extracted project: {path}")
        relative_path = resolved.relative_to(asset_root).as_posix()
        digest = hashlib.sha256(resolved.read_bytes()).hexdigest()
        content_documents.append({"documentId": relative_path, "type": kind, "path": relative_path, "sizeBytes": resolved.stat().st_size, "sha256": digest})
    add_document(project_file, "project")
    scenes = sorted((asset_root / "Scenes").rglob("*.gscene")) if (asset_root / "Scenes").is_dir() else []
    timelines = sorted((asset_root / "Timelines").rglob("*.gtimeline")) if (asset_root / "Timelines").is_dir() else []
    require(scenes and timelines, "extracted project must contain at least one scene and one timeline document")
    for document in scenes: add_document(document, "scene")
    for document in timelines: add_document(document, "timeline")
    roots = {
        "assets": "assets",
        "nativeArtifacts": profile["nativeArtifactsRoot"],
        "shaderArtifacts": profile["shaderArtifactsRoot"],
    }
    dependencies = project["dependencies"]
    canonical = []
    seen = set()
    for index, asset in enumerate(dependencies):
        require(isinstance(asset, dict), f"dependency {index} must be an object")
        for key in ("assetId", "path", "sizeBytes", "sha256", "dependencies"):
            require(key in asset, f"dependency {index} is missing {key}")
        require(isinstance(asset["assetId"], str) and asset["assetId"] and asset["assetId"] not in seen, f"dependency {index} has a duplicate/invalid asset ID")
        seen.add(asset["assetId"])
        canonical.append("\0".join((asset["assetId"], asset["path"], str(asset["sizeBytes"]), asset["sha256"], ",".join(sorted(asset["dependencies"])))) )
    for asset in dependencies:
        require(set(asset["dependencies"]) <= seen, f"asset {asset['assetId']} references a dependency outside the Level 2 export closure")
    closure_hash = hashlib.sha256("\n".join(sorted(canonical)).encode("utf-8")).hexdigest()
    manifest = {
        "schema": SCHEMA,
        "exportId": profile["exportId"],
        "project": {"id": project["projectId"], "name": project["projectName"], "version": profile["projectVersion"]},
        "game": {"entrySceneId": profile["entrySceneId"]},
        "runtime": profile["runtime"],
        "renderer": profile["renderer"],
        "android": profile["android"],
        "build": profile["build"],
        "roots": roots,
        "assets": {"dependencyClosureSha256": closure_hash, "dependencies": dependencies},
        "contentDocuments": content_documents,
        "nativeLibraries": native_libraries,
        "shaderArtifacts": profile["shaderArtifacts"],
        "integration": profile["integration"],
    }
    if profile.get("ads") is not None:
        manifest["ads"] = profile["ads"]
    if profile.get("sourceRevision") is not None:
        manifest["sourceRevision"] = profile["sourceRevision"]
    validate_instance(manifest, "gplatform-android-export-manifest.v1.schema.json", "composed Android export manifest")
    output_path.parent.mkdir(parents=True, exist_ok=True)
    temp = output_path.with_suffix(output_path.suffix + ".tmp")
    temp.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    os.replace(temp, output_path)
    return manifest


def main(argv=None):
    parser = argparse.ArgumentParser(description="Compose the versioned Android manifest from Level 2 project export output and an Android profile.")
    parser.add_argument("project_export_manifest", type=Path)
    parser.add_argument("android_profile", type=Path)
    parser.add_argument("--asset-root", required=True, type=Path, help="Extracted/cooked project root inside the Android export workspace.")
    parser.add_argument("--output", required=True, type=Path, help="Output manifest path inside the workspace.")
    args = parser.parse_args(argv)
    try:
        require(__import__("sys").version_info >= (3, 10), "Python 3.10 or newer is required")
        manifest = compose(args.project_export_manifest, args.android_profile, args.asset_root, args.output)
        print(json.dumps({"status": "composed", "schema": manifest["schema"], "exportId": manifest["exportId"], "dependencyCount": len(manifest["assets"]["dependencies"]), "manifest": str(args.output.resolve())}, indent=2))
        return 0
    except (ComposeError, OSError, ValueError, KeyError, TypeError) as exc:
        print(json.dumps({"status": "failed", "error": str(exc)}), file=__import__("sys").stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
