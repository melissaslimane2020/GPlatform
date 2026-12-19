#!/usr/bin/env python3
"""Prepare deterministic GLSL ES source artifacts for Android driver compilation."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import time
import tempfile
from pathlib import Path, PurePosixPath
from gplatform_android_schema import validate_instance

BUILD_SCHEMA = "gplatform.android-gles-shader-build.v1"
OUTPUT_SCHEMA = "gplatform.android-gles-shader-artifacts.v1"
VERSION = "1.0.0"
ID = re.compile(r"^[A-Za-z0-9_.-]+$")
MACRO = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
INCLUDE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]\s*$', re.M)
VERSION_DIRECTIVE = re.compile(r"^\s*#\s*version\s+(100|300|310|320)\s*(es)?\s*$", re.M)
MAIN = re.compile(r"\bvoid\s+main\s*\(")


class GlesShaderPipelineError(RuntimeError):
    pass


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def atomic_write(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temp_name = tempfile.mkstemp(prefix="." + path.name + ".", suffix=".tmp", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temp_name, path)
    except Exception:
        Path(temp_name).unlink(missing_ok=True)
        raise


def safe_path(root: Path, value: str, label: str, must_exist: bool = True, expect_directory: bool = False) -> Path:
    if not isinstance(value, str) or not value or "\x00" in value:
        raise GlesShaderPipelineError(f"{label} must be a non-empty relative path")
    rel = PurePosixPath(value.replace("\\", "/"))
    if rel.is_absolute() or any(part in ("", ".", "..") for part in rel.parts):
        raise GlesShaderPipelineError(f"Unsafe relative path for {label}: {value}")
    candidate = root.joinpath(*rel.parts)
    resolved = candidate.resolve(strict=must_exist)
    if not resolved.is_relative_to(root.resolve()):
        raise GlesShaderPipelineError(f"{label} escapes projectRoot: {value}")
    if must_exist and (not resolved.is_dir() if expect_directory else not resolved.is_file()):
        raise GlesShaderPipelineError(f"{label} has the wrong filesystem type: {value}")
    return resolved


def strip_comments(source: str) -> str:
    # Preserve newlines and offsets sufficiently for deterministic structural checks.
    return re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: "\n" * m.group(0).count("\n"), source, flags=re.S)


def validate_structure(source: str, shader_id: str) -> None:
    clean = strip_comments(source)
    if "\x00" in source:
        raise GlesShaderPipelineError(f"{shader_id}: source contains NUL")
    if not MAIN.search(clean):
        raise GlesShaderPipelineError(f"{shader_id}: GLSL ES entry point 'void main()' is missing")
    stack = []
    pairs = {")": "(", "}": "{", "]": "["}
    for index, char in enumerate(clean):
        if char in "({[":
            stack.append((char, index))
        elif char in ")}]":
            if not stack or stack[-1][0] != pairs[char]:
                raise GlesShaderPipelineError(f"{shader_id}: unbalanced delimiter at character {index}")
            stack.pop()
    if stack:
        raise GlesShaderPipelineError(f"{shader_id}: unclosed delimiter at character {stack[-1][1]}")


def expand_includes(source_path: Path, root: Path, include_dirs: list[Path]):
    visited: set[Path] = set()
    active: list[Path] = []
    dependencies: dict[str, Path] = {}

    def expand(path: Path, is_root: bool) -> str:
        path = path.resolve(strict=True)
        if not path.is_relative_to(root):
            raise GlesShaderPipelineError(f"Include escapes projectRoot: {path}")
        if len(active) >= 64:
            raise GlesShaderPipelineError("GLSL ES include depth exceeds the 64-file safety limit")
        if path in active:
            chain = " -> ".join(p.relative_to(root).as_posix() for p in active + [path])
            raise GlesShaderPipelineError(f"GLSL ES include cycle: {chain}")
        if path in visited:
            # Repeated includes are expanded at each call site; visited only records identity.
            pass
        active.append(path)
        if path.stat().st_size > 4 * 1024 * 1024:
            raise GlesShaderPipelineError(f"Shader source/include exceeds the 4 MiB file limit: {path.relative_to(root)}")
        try:
            text = path.read_text(encoding="utf-8").replace("\r\n", "\n").replace("\r", "\n")
        except (OSError, UnicodeError) as error:
            raise GlesShaderPipelineError(f"Cannot read UTF-8 shader source {path}: {error}") from error
        if not is_root and re.search(r"^\s*#\s*version\b", text, re.M):
            raise GlesShaderPipelineError(f"Included GLSL ES file must not declare #version: {path.relative_to(root)}")

        original_lines = text.splitlines(keepends=True)
        cleaned_lines = strip_comments(text).splitlines(keepends=True)
        expanded_lines = []
        for line_index, original_line in enumerate(original_lines):
            cleaned_line = cleaned_lines[line_index] if line_index < len(cleaned_lines) else original_line
            match = INCLUDE.fullmatch(cleaned_line.rstrip("\r\n"))
            if not match:
                expanded_lines.append(original_line)
                continue
            name = match.group(1)
            rel = PurePosixPath(name.replace("\\", "/"))
            if rel.is_absolute() or any(part in ("", ".", "..") for part in rel.parts):
                raise GlesShaderPipelineError(f"Unsafe include path '{name}' in {path.relative_to(root)}")
            options = [path.parent.joinpath(*rel.parts)] + [directory.joinpath(*rel.parts) for directory in include_dirs]
            child = next((candidate.resolve() for candidate in options if candidate.is_file()), None)
            if child is None:
                raise GlesShaderPipelineError(f"Missing include '{name}' in {path.relative_to(root)}")
            if not child.is_relative_to(root):
                raise GlesShaderPipelineError(f"Include escapes projectRoot: {name}")
            dependencies[child.relative_to(root).as_posix()] = child
            child_text = expand(child, False)
            expanded_lines.append(child_text)
            if original_line.endswith(("\n", "\r")) and child_text and not child_text.endswith(("\n", "\r")):
                expanded_lines.append("\n")
        expanded = "".join(expanded_lines)
        if re.search(r"^\s*#\s*include\b", strip_comments(expanded), re.M):
            raise GlesShaderPipelineError(f"Unsupported/malformed include directive in {path.relative_to(root)}")
        active.pop()
        visited.add(path)
        return expanded

    return expand(source_path, True), dependencies


def prepare_manifest(manifest_path: Path, output_dir: Path, cache_dir: Path | None = None):
    pipeline_started = time.perf_counter()
    manifest_path = manifest_path.resolve(strict=True)
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise GlesShaderPipelineError(f"Cannot read GLES shader build manifest: {error}") from error
    validate_instance(manifest, "gplatform-android-gles-shader-build.v1.schema.json", "Android GLES shader build manifest")
    if not isinstance(manifest, dict) or manifest.get("schema") != BUILD_SCHEMA:
        raise GlesShaderPipelineError(f"Manifest schema must be {BUILD_SCHEMA}")
    revision = manifest.get("sourceRevision")
    if revision is not None and (not isinstance(revision, str) or not re.fullmatch(r"[0-9a-fA-F]{40}|[0-9a-fA-F]{64}", revision)):
        raise GlesShaderPipelineError("sourceRevision must be a full 40- or 64-character Git revision")
    project_value = manifest.get("projectRoot", ".")
    project_relative = PurePosixPath(project_value.replace("\\", "/")) if isinstance(project_value, str) else PurePosixPath("/")
    if not isinstance(project_value, str) or project_relative.is_absolute() or any(part in ("", ".", "..") for part in project_relative.parts):
        raise GlesShaderPipelineError("projectRoot must be relative and cannot traverse upward")
    root = (manifest_path.parent / Path(*project_relative.parts)).resolve(strict=True)
    variants = manifest.get("variants")
    if not isinstance(variants, list) or not variants or len(variants) > 4096:
        raise GlesShaderPipelineError("variants must contain between 1 and 4096 entries")
    declared_dirs = manifest.get("includeDirectories", [])
    if not isinstance(declared_dirs, list) or len(declared_dirs) > 128:
        raise GlesShaderPipelineError("includeDirectories must contain at most 128 entries")
    include_dirs = []
    for value in declared_dirs:
        directory = safe_path(root, value, "include directory", expect_directory=True)
        if not directory.is_dir():
            raise GlesShaderPipelineError(f"Include path is not a directory: {value}")
        include_dirs.append(directory)

    output_dir = output_dir.resolve()
    output_dir.mkdir(parents=True, exist_ok=True)
    if cache_dir:
        cache_dir = cache_dir.resolve()
        cache_dir.mkdir(parents=True, exist_ok=True)

    seen = set()
    artifacts = []
    for item in variants:
        variant_started = time.perf_counter()
        if not isinstance(item, dict):
            raise GlesShaderPipelineError("Each GLES shader variant must be an object")
        shader_id = item.get("id")
        if not isinstance(shader_id, str) or not ID.fullmatch(shader_id) or shader_id in (".", "..") or shader_id.casefold() in seen:
            raise GlesShaderPipelineError(f"Invalid or duplicate shader ID: {shader_id}")
        seen.add(shader_id.casefold())
        if item.get("backend", "opengles") != "opengles":
            raise GlesShaderPipelineError(f"{shader_id}: GLES source cannot be built for a non-GLES backend")
        stage = item.get("stage")
        if stage not in ("vert", "frag", "vertex", "fragment"):
            raise GlesShaderPipelineError(f"{shader_id}: GLES 3.0 baseline supports vertex/fragment stages only")
        stage = {"vertex": "vert", "fragment": "frag"}.get(stage, stage)
        if item.get("entryPoint", "main") != "main":
            raise GlesShaderPipelineError(f"{shader_id}: GLSL ES requires the main entry point")
        defines = item.get("defines", {})
        safe_define_value = re.compile(r"^(?:[A-Za-z_][A-Za-z0-9_]*|[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?)$")
        if not isinstance(defines, dict) or any(not isinstance(k, str) or not MACRO.fullmatch(k) or
                isinstance(v, str) and not safe_define_value.fullmatch(v) or
                not isinstance(v, (str, int, bool)) for k, v in defines.items()):
            raise GlesShaderPipelineError(f"{shader_id}: defines must use safe scalar GLSL tokens")
        capabilities = item.get("requiredCapabilities", [])
        if not isinstance(capabilities, list) or not all(isinstance(x, str) and x for x in capabilities):
            raise GlesShaderPipelineError(f"{shader_id}: invalid requiredCapabilities")
        if len(capabilities) != len(set(capabilities)):
            raise GlesShaderPipelineError(f"{shader_id}: requiredCapabilities must be unique")
        source_path = safe_path(root, item.get("source", ""), shader_id + ".source")
        expanded, dependencies = expand_includes(source_path, root, include_dirs)
        cleaned_source = strip_comments(expanded)
        first_source_line = next((line.strip() for line in cleaned_source.splitlines() if line.strip()), "")
        if not VERSION_DIRECTIVE.fullmatch(first_source_line):
            raise GlesShaderPipelineError(f"{shader_id}: #version 300 es must be the first non-comment source line")
        versions = VERSION_DIRECTIVE.findall(cleaned_source)
        if len(versions) != 1:
            raise GlesShaderPipelineError(f"{shader_id}: exactly one GLSL ES #version directive is required")
        version_number, es_suffix = versions[0]
        if version_number != "300" or es_suffix != "es":
            raise GlesShaderPipelineError(f"{shader_id}: the current Android GLES baseline requires #version 300 es")
        version = version_number + " es"
        clean = strip_comments(expanded)
        validate_structure(clean, shader_id)
        # Defines are injected after #version, never before it.
        define_lines = []
        for key in sorted(defines):
            value = defines[key]
            define_lines.append(f"#define {key} {str(value).lower() if isinstance(value, bool) else value}")
        if define_lines:
            match = VERSION_DIRECTIVE.search(expanded)
            insert_at = match.end()
            expanded = expanded[:insert_at] + "\n" + "\n".join(define_lines) + expanded[insert_at:]
        expanded = expanded.replace("\r\n", "\n").replace("\r", "\n")
        source_bytes = expanded.encode("utf-8")
        if len(source_bytes) > 16 * 1024 * 1024:
            raise GlesShaderPipelineError(f"{shader_id}: expanded GLSL ES source exceeds the 16 MiB limit")
        dependency_hashes = {name: sha256_file(path) for name, path in sorted(dependencies.items())}
        source_hash_material = json.dumps({
            "source": sha256_bytes(source_bytes),
            "dependencies": dependency_hashes,
            "stage": stage,
            "version": version,
            "defines": defines,
        }, sort_keys=True, separators=(",", ":")).encode()
        source_hash = sha256_bytes(source_hash_material)
        build_key = sha256_bytes(json.dumps({
            "sourceHash": source_hash, "target": "opengles3.0",
            "stage": stage, "cookerVersion": VERSION,
        }, sort_keys=True, separators=(",", ":")).encode())
        destination = output_dir / (shader_id + ".glsl")
        cache_hit = False
        if cache_dir:
            cached = cache_dir / (build_key + ".glsl")
            metadata = cache_dir / (build_key + ".json")
            if cached.is_file() and metadata.is_file():
                try:
                    cache_meta = json.loads(metadata.read_text(encoding="utf-8"))
                    cache_hit = cache_meta.get("buildKey") == build_key and cache_meta.get("sha256") == sha256_file(cached)
                except (OSError, ValueError):
                    cache_hit = False
            if cache_hit:
                atomic_write(destination, cached.read_bytes())
            else:
                atomic_write(destination, source_bytes)
                atomic_write(cached, source_bytes)
                atomic_write(metadata, (json.dumps({"buildKey": build_key, "sha256": sha256_bytes(source_bytes)}, sort_keys=True) + "\n").encode())
        else:
            atomic_write(destination, source_bytes)
        artifacts.append({
            "id": shader_id, "backend": "opengles", "target": "opengles3.0",
            "targetEnvironment": "opengles3.0", "language": "glsl-es", "languageVersion": version,
            "stage": stage, "entryPoint": "main", "path": destination.name,
            "sourceHash": source_hash, "dependencyHashes": dependency_hashes,
            "requiredCapabilities": capabilities, "defines": defines,
            "compiler": "GPlatform GLES source cooker", "compilerVersion": VERSION,
            "validationLevel": "source-policy-only", "runtimeCompilationRequired": True,
            "buildKey": build_key, "sha256": sha256_file(destination),
            "sizeBytes": destination.stat().st_size, "cacheHit": cache_hit,
            "preparationDurationMs": round((time.perf_counter() - variant_started) * 1000.0, 3),
        })
    result = {
        "schema": OUTPUT_SCHEMA, "status": "source-prepared",
        "targetEnvironment": "opengles3.0", "language": "glsl-es",
        "validationLevel": "source-policy-only", "runtimeCompilationRequired": True,
        "artifacts": artifacts,
        "totalDurationMs": round((time.perf_counter() - pipeline_started) * 1000.0, 3),
    }
    if revision is not None:
        result["sourceRevision"] = revision
    validate_instance(result, "gplatform-android-gles-shader-artifacts.v1.schema.json", "Android GLES shader artifacts report")
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description="Prepare and validate GLSL ES source assets for Android GLES runtime compilation.")
    parser.add_argument("manifest", type=Path)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--output-manifest", type=Path)
    parser.add_argument("--cache-dir", type=Path)
    args = parser.parse_args(argv)
    try:
        result = prepare_manifest(args.manifest, args.output_dir, args.cache_dir)
        rendered = json.dumps(result, indent=2, ensure_ascii=False) + "\n"
        if args.output_manifest:
            atomic_write(args.output_manifest, rendered.encode("utf-8"))
        print(rendered, end="")
        return 0
    except (OSError, ValueError, GlesShaderPipelineError) as error:
        print(json.dumps({"schema": OUTPUT_SCHEMA, "status": "failed", "error": str(error)}, ensure_ascii=False), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
