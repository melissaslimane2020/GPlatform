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
    require(profile.get("schema") == "gplatform.android-profile.v1", "Android profile schema must be gplatform.android-profile.v1")
    require(project.get("schema") == PROJECT_SCHEMA, f"Level 2 project manifest must use {PROJECT_SCHEMA}")
    require(isinstance(project.get("dependencies"), list), "Level 2 manifest dependencies array is missing")
    for key in ("projectId", "projectName"):
        require(isinstance(project.get(key), str) and project[key], f"Level 2 manifest {key} is missing")
    for key in ("exportId", "projectVersion", "entrySceneId", "runtime", "renderer", "android", "build", "nativeLibraries", "shaderArtifacts", "integration", "nativeArtifactsRoot", "shaderArtifactsRoot"):
        require(key in profile, f"Android profile field {key} is required")
    if profile["build"].get("variant") == "release":
        require(isinstance(profile.get("sourceRevision"), str) and re.fullmatch(r"[0-9a-fA-F]{40}|[0-9a-fA-F]{64}", profile["sourceRevision"]),
                "Release Android profile must include sourceRevision")
        require(isinstance(profile["build"].get("expectedSigningCertificateSha256"), str) and
                re.fullmatch(r"[0-9a-fA-F]{64}", profile["build"]["expectedSigningCertificateSha256"]),
                "Release Android profile must pin expectedSigningCertificateSha256")
    workspace = output_path.parent.resolve(strict=True)
    roots = {
        "assets": workspace_relative(workspace, asset_root, "asset root"),
        "nativeArtifacts": workspace_relative(workspace, profile_path.parent / profile["nativeArtifactsRoot"], "native artifacts root"),
        "shaderArtifacts": workspace_relative(workspace, profile_path.parent / profile["shaderArtifactsRoot"], "shader artifacts root"),
    }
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
        "nativeLibraries": profile["nativeLibraries"],
        "shaderArtifacts": profile["shaderArtifacts"],
        "integration": profile["integration"],
    }
    if profile.get("sourceRevision") is not None:
        manifest["sourceRevision"] = profile["sourceRevision"]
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
