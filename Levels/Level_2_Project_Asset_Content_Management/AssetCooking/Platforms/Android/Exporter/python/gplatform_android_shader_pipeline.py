#!/usr/bin/env python3
"""Host-side, reproducible Vulkan GLSL -> SPIR-V cooking for GPlatform Android."""
from __future__ import annotations
import argparse, hashlib, json, os, platform, re, subprocess, sys, tempfile, time
from pathlib import Path, PurePosixPath
from gplatform_android_schema import validate_instance

HERE = Path(__file__).resolve().parent
DEFAULT_LOCK = HERE.parent / "toolchain" / "android-shader-toolchain.lock.json"
MAGIC = b"\x03\x02#\x07"
ID = re.compile(r"^[A-Za-z0-9_.-]+$")
MACRO = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
INCLUDE = re.compile(r'^\s*#\s*include\s*["<]([^">]+)[">]', re.M)
BUILD_SCHEMA = "gplatform.android-shader-build.v1"
OUTPUT_SCHEMA = "gplatform.android-shader-artifacts.v1"
INTERFACE_SCHEMA = "gplatform.shader-interface-contract.v1"

class ShaderPipelineError(RuntimeError):
    pass

def digest(path):
    h = hashlib.sha256()
    with Path(path).open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()

def tool_identity(path, timeout=12):
    """Return a stable, content-bound identity for an external shader tool."""
    executable_path = Path(path).expanduser().resolve(strict=True)
    if not executable_path.is_file() or (os.name != "nt" and not os.access(executable_path, os.X_OK)):
        raise ShaderPipelineError(f"Shader tool is not an executable file: {executable_path}")
    try:
        result = subprocess.run([str(executable_path), "--version"], capture_output=True,
                                text=True, timeout=timeout, check=False)
    except (OSError, subprocess.TimeoutExpired) as error:
        raise ShaderPipelineError(f"Cannot inspect shader tool version: {executable_path}: {error}") from error
    output = (result.stdout + "\n" + result.stderr).strip()
    if result.returncode != 0 or not output:
        raise ShaderPipelineError(f"Shader tool did not provide a successful --version response: {executable_path}")
    return {"path": str(executable_path), "version": output.splitlines()[0].strip(),
            "sha256": digest(executable_path)}


def atomic_write(path, data):
    path = Path(path); path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(prefix="." + path.name + ".", suffix=".tmp", dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data); f.flush(); os.fsync(f.fileno())
        os.replace(tmp, path)
    except Exception:
        Path(tmp).unlink(missing_ok=True)
        raise

def safe_file(root, value, label):
    if not isinstance(value, str) or not value or "\x00" in value:
        raise ShaderPipelineError(f"{label} must be a relative path")
    rel = PurePosixPath(value.replace("\\", "/"))
    if rel.is_absolute() or any(p in ("", ".", "..") for p in rel.parts):
        raise ShaderPipelineError(f"Unsafe path for {label}: {value}")
    path = (root.joinpath(*rel.parts)).resolve(strict=True)
    if not path.is_relative_to(root.resolve()) or not path.is_file():
        raise ShaderPipelineError(f"{label} escapes projectRoot or is not a file: {value}")
    return path

def load_lock(path):
    try: lock = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError) as e: raise ShaderPipelineError(f"Cannot read shader lock: {e}") from e
    validate_instance(lock, "gplatform-android-shader-toolchain-lock.v1.schema.json", "Android shader toolchain lock")
    required = ("ndkRevision", "glslcRelativePath", "validatorRelativePath", "reflectionRelativePath",
                "targetEnvironment", "spirvVersion", "timeoutSeconds")
    if lock.get("schema") != "gplatform.android-shader-toolchain-lock.v1" or any(k not in lock for k in required):
        raise ShaderPipelineError("Invalid Android shader toolchain lock")
    if lock["targetEnvironment"] not in ("vulkan1.0", "vulkan1.1", "vulkan1.2", "vulkan1.3"):
        raise ShaderPipelineError("Unsupported Vulkan target environment")
    if lock["spirvVersion"] not in ("spv1.0", "spv1.3", "spv1.4", "spv1.5", "spv1.6"):
        raise ShaderPipelineError("Unsupported SPIR-V target version")
    if not isinstance(lock["timeoutSeconds"], int) or not 1 <= lock["timeoutSeconds"] <= 600:
        raise ShaderPipelineError("Invalid shader tool timeout")
    return lock

def resolve_ndk(explicit, lock):
    sdk = os.environ.get("ANDROID_SDK_ROOT") or os.environ.get("ANDROID_HOME")
    candidates = [explicit] if explicit else [os.environ.get("ANDROID_NDK_ROOT"), os.environ.get("ANDROID_NDK_HOME")]
    if not explicit and not any(candidates) and sdk:
        candidates = [str(Path(sdk) / "ndk" / lock["ndkRevision"])]
    candidate = next((Path(p).expanduser() for p in candidates if p), None)
    if candidate is None: raise ShaderPipelineError("Set --ndk-root or ANDROID_NDK_ROOT to the locked NDK")
    ndk = candidate.resolve()
    props = ndk / "source.properties"
    match = re.search(r"^Pkg\.Revision\s*=\s*(.+)$", props.read_text(encoding="utf-8", errors="replace"), re.M) if props.is_file() else None
    actual = match.group(1).strip() if match else None
    if actual != lock["ndkRevision"]:
        raise ShaderPipelineError(f"NDK revision mismatch: expected {lock['ndkRevision']}, found {actual or 'unknown'}")
    return ndk

def executable(name):
    return name + (".exe" if platform.system().lower() == "windows" else "")

def resolve_tool(name, ndk, relative, env, required=True, pinned=False):
    path = Path(os.environ[env]).expanduser().resolve() if os.environ.get(env) else (ndk / relative / executable(name)).resolve()
    if pinned and not path.is_relative_to(ndk.resolve()):
        raise ShaderPipelineError(f"{name} must come from the locked NDK: {path}")
    if not path.is_file() or (os.name != "nt" and not os.access(path, os.X_OK)):
        if required: raise ShaderPipelineError(f"Missing/non-executable {name}: {path}; configure {env}")
        return None
    return path

def identity(path, timeout):
    try:
        p = subprocess.run([str(path), "--version"], capture_output=True, text=True, timeout=timeout, shell=False)
    except (OSError, subprocess.TimeoutExpired) as e:
        raise ShaderPipelineError(f"Cannot query {path}: {e}") from e
    output = (p.stdout + "\n" + p.stderr).strip()
    if p.returncode or not output: raise ShaderPipelineError(f"Version probe failed for {path}: {output}")
    return {"version": output.splitlines()[0].strip(), "sha256": digest(path)}

def run(command, timeout, label):
    try:
        p = subprocess.run(command, capture_output=True, text=True, timeout=timeout, shell=False)
    except subprocess.TimeoutExpired as e: raise ShaderPipelineError(f"{label} timed out after {timeout}s") from e
    except OSError as e: raise ShaderPipelineError(f"Cannot start {label}: {e}") from e
    output = (p.stdout + "\n" + p.stderr).strip()
    if p.returncode: raise ShaderPipelineError(f"{label} failed ({p.returncode}): {output[-8000:]}")
    return output

def dependencies(source, root, include_dirs):
    found, active, visited = {}, set(), set()
    def visit(path):
        path = path.resolve(strict=True)
        if path in active: raise ShaderPipelineError(f"Shader include cycle: {path.relative_to(root)}")
        if path in visited: return
        if not path.is_relative_to(root): raise ShaderPipelineError("Shader include escapes projectRoot")
        active.add(path)
        for name in INCLUDE.findall(path.read_text(encoding="utf-8")):
            options = [path.parent / name] + [d / name for d in include_dirs]
            child = next((p.resolve() for p in options if p.is_file()), None)
            if child is None: raise ShaderPipelineError(f"Missing include '{name}' in {path.relative_to(root)}")
            if not child.is_relative_to(root): raise ShaderPipelineError(f"Include escapes projectRoot: {name}")
            found[child.as_posix()] = child; visit(child)
        active.remove(path); visited.add(path)
    visit(source)
    return sorted(found.values(), key=lambda p: p.as_posix())

def source_hash(source, deps, root):
    h = hashlib.sha256()
    for p in [source] + deps:
        h.update(p.relative_to(root).as_posix().encode()); h.update(b"\0"); h.update(bytes.fromhex(digest(p)))
    return h.hexdigest()

def validate_spirv(validator, path, target, timeout):
    data = path.read_bytes()
    if len(data) < 20 or len(data) % 4 or data[:4] != MAGIC:
        raise ShaderPipelineError(f"Invalid/truncated SPIR-V module: {path}")
    run([str(validator), "--target-env", target, str(path)], timeout, "spirv-val")

def compile_manifest(manifest_path, output_dir, lock_path=DEFAULT_LOCK, ndk_root=None, cache_dir=None, optimize=False, timeout=None):
    pipeline_started = time.perf_counter()
    lock = load_lock(lock_path)
    manifest_path = Path(manifest_path).resolve(strict=True)
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    validate_instance(manifest, "gplatform-android-shader-build.v1.schema.json", "Android shader build manifest")
    if manifest.get("schema") != BUILD_SCHEMA: raise ShaderPipelineError(f"Manifest schema must be {BUILD_SCHEMA}")
    source_revision = manifest.get("sourceRevision")
    if source_revision is not None and (not isinstance(source_revision, str) or
            not re.fullmatch(r"[0-9a-fA-F]{40}|[0-9a-fA-F]{64}", source_revision)):
        raise ShaderPipelineError("sourceRevision must be a full 40- or 64-character Git revision")
    project_value = manifest.get("projectRoot", ".")
    if not isinstance(project_value, str) or Path(project_value).is_absolute() or ".." in PurePosixPath(project_value).parts:
        raise ShaderPipelineError("projectRoot must be relative to the manifest and cannot traverse upward")
    root = (manifest_path.parent / project_value).resolve(strict=True)
    variants = manifest.get("variants")
    if not isinstance(variants, list) or not variants: raise ShaderPipelineError("variants must be a non-empty array")
    ndk = resolve_ndk(ndk_root, lock)
    timeout = lock["timeoutSeconds"] if timeout is None else timeout
    if not isinstance(timeout, int) or not 1 <= timeout <= 600:
        raise ShaderPipelineError("timeout must be between 1 and 600 seconds")
    glslc = resolve_tool("glslc", ndk, lock["glslcRelativePath"], "GPLATFORM_GLSLC", pinned=True)
    validator = resolve_tool("spirv-val", ndk, lock["validatorRelativePath"], "GPLATFORM_SPIRV_VAL")
    reflector = resolve_tool("spirv-cross", ndk, lock["reflectionRelativePath"], "GPLATFORM_SPIRV_CROSS")
    optimizer = resolve_tool("spirv-opt", ndk, lock.get("optimizerRelativePath", "shader-tools"), "GPLATFORM_SPIRV_OPT", required=optimize)
    tools = {"glslc": identity(glslc, timeout), "spirv-val": identity(validator, timeout), "spirv-cross": identity(reflector, timeout)}
    if optimizer: tools["spirv-opt"] = identity(optimizer, timeout)
    declared = manifest.get("includeDirectories", [])
    if not isinstance(declared, list): raise ShaderPipelineError("includeDirectories must be an array")
    include_dirs = []
    for value in declared:
        if not isinstance(value, str):
            raise ShaderPipelineError("includeDirectories must contain relative path strings")
        p = (root / value).resolve(strict=True)
        if not p.is_dir() or not p.is_relative_to(root):
            raise ShaderPipelineError(f"Invalid include directory: {value}")
        include_dirs.append(p)
    output_dir = Path(output_dir).resolve(); output_dir.mkdir(parents=True, exist_ok=True)
    cache_dir = Path(cache_dir).resolve() if cache_dir else None
    if cache_dir: cache_dir.mkdir(parents=True, exist_ok=True)
    seen, artifacts = set(), []
    for item in variants:
        variant_started = time.perf_counter()
        compile_duration = validation_duration = reflection_duration = optimization_duration = 0.0
        if not isinstance(item, dict): raise ShaderPipelineError("Shader variants must be objects")
        sid, stage = item.get("id"), item.get("stage")
        if not isinstance(sid, str) or not ID.fullmatch(sid) or sid in (".", "..") or sid.casefold() in seen:
            raise ShaderPipelineError(f"Invalid or duplicate shader ID: {sid}")
        seen.add(sid.casefold())
        if item.get("backend", "vulkan") != "vulkan": raise ShaderPipelineError("GLES shaders must use the separate GLES path")
        if stage not in ("vert", "frag", "comp", "geom", "tesc", "tese", "mesh", "task"):
            raise ShaderPipelineError(f"Invalid shader stage: {stage}")
        entry = item.get("entryPoint", "main")
        if not isinstance(entry, str) or not MACRO.fullmatch(entry): raise ShaderPipelineError(f"Invalid entry point: {entry}")
        defines = item.get("defines", {})
        if not isinstance(defines, dict): raise ShaderPipelineError(f"defines must be an object: {sid}")
        for k, v in defines.items():
            if not isinstance(k, str) or not MACRO.fullmatch(k) or not isinstance(v, (str, int, bool)) or (isinstance(v, str) and any(c in v for c in "\r\n\x00")):
                raise ShaderPipelineError(f"Invalid macro definition in {sid}")
        caps = item.get("requiredCapabilities", [])
        if not isinstance(caps, list) or not all(isinstance(x, str) and x for x in caps) or len(caps) != len(set(caps)):
            raise ShaderPipelineError(f"Invalid requiredCapabilities in {sid}")
        contract_path = safe_file(root, item.get("interfaceContract", ""), sid + ".interfaceContract")
        try:
            if contract_path.stat().st_size > 4 * 1024 * 1024:
                raise ShaderPipelineError(f"Level 5 interface contract for {sid} exceeds the 4 MiB limit")
            contract = json.loads(contract_path.read_text(encoding="utf-8"))
        except (OSError, ValueError) as error:
            raise ShaderPipelineError(f"Cannot read Level 5 interface contract for {sid}: {error}") from error
        if not isinstance(contract, dict) or contract.get("schema") != INTERFACE_SCHEMA:
            raise ShaderPipelineError(f"{sid}: interface contract schema must be {INTERFACE_SCHEMA}")
        if (contract.get("shaderId") != sid or contract.get("backend") != "vulkan" or
                contract.get("stage") != stage or contract.get("entryPoint") != entry or
                not isinstance(contract.get("engineShaderAbiVersion"), str) or
                not contract["engineShaderAbiVersion"] or len(contract["engineShaderAbiVersion"]) > 64 or
                not isinstance(contract.get("expectedInterfaceHash"), str) or
                not re.fullmatch(r"[0-9a-f]{64}", contract["expectedInterfaceHash"]) or
                not isinstance(contract.get("expectedReflection"), dict) or
                contract.get("requiredCapabilities") != caps):
            raise ShaderPipelineError(f"{sid}: Level 5 interface contract does not match shader identity/stage/entry/capabilities")
        contract_hash = digest(contract_path)
        source = safe_file(root, item.get("source", ""), sid + ".source")
        deps = dependencies(source, root, include_dirs)
        src_hash = source_hash(source, deps, root)
        args = [str(glslc), "--target-env=" + lock["targetEnvironment"], "--target-spv=" + lock["spirvVersion"],
                "-fshader-stage=" + stage, "-fentry-point=" + entry]
        for d in [source.parent] + include_dirs: args.append("-I" + str(d))
        for k in sorted(defines):
            v = defines[k]; args.append(f"-D{k}={str(v).lower() if isinstance(v, bool) else v}")
        material = {"sourceHash": src_hash, "glslc": tools["glslc"], "validator": tools["spirv-val"],
                    "reflector": tools["spirv-cross"], "target": lock["targetEnvironment"], "spirv": lock["spirvVersion"],
                    "stage": stage, "entry": entry, "defines": defines,
                    "includes": [p.relative_to(root).as_posix() for p in include_dirs],
                    "optimizer": tools.get("spirv-opt") if optimize else None,
                     "interfaceContractSha256": contract_hash,
                     "engineShaderAbiVersion": contract["engineShaderAbiVersion"],
                     "expectedInterfaceHash": contract["expectedInterfaceHash"]}
        key = hashlib.sha256(json.dumps(material, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
        dest = output_dir / (sid + ".spv")
        cached = cache_dir / (key + ".spv") if cache_dir else None
        meta = cache_dir / (key + ".json") if cache_dir else None
        hit = False
        if cached and meta and cached.is_file() and meta.is_file():
            try:
                m = json.loads(meta.read_text(encoding="utf-8"))
                hit = m.get("buildKey") == key and m.get("sha256") == digest(cached)
            except (OSError, ValueError): hit = False
        if hit:
            temp = cached
            try:
                validation_started = time.perf_counter()
                validate_spirv(validator, temp, lock["targetEnvironment"], timeout)
                validation_duration += (time.perf_counter() - validation_started) * 1000.0
            except ShaderPipelineError:
                cached.unlink(missing_ok=True); meta.unlink(missing_ok=True); hit = False
        if not hit:
            fd, tmp = tempfile.mkstemp(prefix="." + sid + ".", suffix=".spv.tmp", dir=output_dir); os.close(fd)
            temp = Path(tmp)
            try:
                compile_started = time.perf_counter()
                run(args + ["-o", str(temp), str(source)], timeout, "glslc " + sid)
                compile_duration += (time.perf_counter() - compile_started) * 1000.0
                validation_started = time.perf_counter()
                validate_spirv(validator, temp, lock["targetEnvironment"], timeout)
                validation_duration += (time.perf_counter() - validation_started) * 1000.0
                if optimize:
                    optimized = temp.with_suffix(".optimized.spv")
                    try:
                        optimization_started = time.perf_counter()
                        run([str(optimizer), "-O", str(temp), "-o", str(optimized)], timeout, "spirv-opt " + sid)
                        optimization_duration += (time.perf_counter() - optimization_started) * 1000.0
                        validation_started = time.perf_counter()
                        validate_spirv(validator, optimized, lock["targetEnvironment"], timeout)
                        validation_duration += (time.perf_counter() - validation_started) * 1000.0
                        os.replace(optimized, temp)
                    finally: optimized.unlink(missing_ok=True)
                if cached and meta:
                    data = temp.read_bytes(); atomic_write(cached, data)
                    atomic_write(meta, (json.dumps({"buildKey": key, "sha256": hashlib.sha256(data).hexdigest()}, sort_keys=True) + "\n").encode())
            except Exception:
                temp.unlink(missing_ok=True); raise
        try:
            reflection_started = time.perf_counter()
            reflection_text = run([str(reflector), str(temp), "--reflect"], timeout, "spirv-cross " + sid)
            reflection_duration += (time.perf_counter() - reflection_started) * 1000.0
            reflection = json.loads(reflection_text)
            if not isinstance(reflection, dict): raise ShaderPipelineError("SPIRV-Cross reflection must be a JSON object")
            if reflection != contract["expectedReflection"]:
                raise ShaderPipelineError(f"{sid}: SPIRV-Cross reflection differs from the Level 5 interface contract")
            reflection_hash = hashlib.sha256(json.dumps(reflection, sort_keys=True, separators=(",", ":")).encode()).hexdigest()
            if reflection_hash != contract["expectedInterfaceHash"]:
                raise ShaderPipelineError(f"{sid}: reflected interface hash differs from the Level 5 interface contract")
            atomic_write(dest, temp.read_bytes())
        except ValueError as e: raise ShaderPipelineError(f"Invalid reflection JSON for {sid}") from e
        finally:
            if not hit: temp.unlink(missing_ok=True)
        artifact_record = {"id": sid, "backend": "vulkan", "target": lock["targetEnvironment"],
            "targetEnvironment": lock["targetEnvironment"], "spirvVersion": lock["spirvVersion"], "stage": stage,
            "entryPoint": entry, "sourceHash": src_hash, "compiler": "Android NDK shaderc/glslc",
            "interfaceContractSchema": INTERFACE_SCHEMA,
            "engineShaderAbiVersion": contract["engineShaderAbiVersion"],
            "interfaceContractSha256": contract_hash,
            "compilerVersion": tools["glslc"]["version"], "compilerBinarySha256": tools["glslc"]["sha256"],
            "validator": "SPIRV-Tools spirv-val", "validatorVersion": tools["spirv-val"]["version"],
            "validatorBinarySha256": tools["spirv-val"]["sha256"], "reflector": "SPIRV-Cross",
            "reflectorVersion": tools["spirv-cross"]["version"], "reflectorBinarySha256": tools["spirv-cross"]["sha256"],
            "requiredCapabilities": caps, "defines": defines,
            "dependencyHashes": {p.relative_to(root).as_posix(): digest(p) for p in deps},
            "reflection": reflection, "interfaceHash": reflection_hash, "path": dest.name, "sha256": digest(dest),
            "sizeBytes": dest.stat().st_size, "buildKey": key, "cacheHit": hit,
             "compileDurationMs": round(compile_duration, 3),
             "validationDurationMs": round(validation_duration, 3),
             "reflectionDurationMs": round(reflection_duration, 3),
             "optimizationDurationMs": round(optimization_duration, 3),
             "durationMs": round((time.perf_counter() - variant_started) * 1000.0, 3),
            "optimization": "spirv-opt -O" if optimize else "none"}
        if optimize:
            artifact_record.update({"optimizer": "SPIRV-Tools spirv-opt",
                "optimizerVersion": tools["spirv-opt"]["version"],
                "optimizerBinarySha256": tools["spirv-opt"]["sha256"]})
        artifacts.append(artifact_record)
    result = {"schema": OUTPUT_SCHEMA, "buildManifest": str(manifest_path), "toolchainLock": str(Path(lock_path).resolve()),
              "ndkRevision": lock["ndkRevision"], "targetEnvironment": lock["targetEnvironment"],
              "spirvVersion": lock["spirvVersion"], "tools": tools, "artifactRoot": str(output_dir),
              "artifacts": artifacts, "status": "validated",
              "totalDurationMs": round((time.perf_counter() - pipeline_started) * 1000.0, 3)}
    if source_revision is not None:
        result["sourceRevision"] = source_revision
    validate_instance(result, "gplatform-android-shader-artifacts.v1.schema.json", "Android shader artifacts report")
    return result

def main(argv=None):
    p = argparse.ArgumentParser(description="Compile, validate and reflect Vulkan shaders for GPlatform Android.")
    p.add_argument("manifest", type=Path); p.add_argument("--output-dir", type=Path, required=True)
    p.add_argument("--output-manifest", type=Path); p.add_argument("--lock", type=Path, default=DEFAULT_LOCK)
    p.add_argument("--ndk-root"); p.add_argument("--cache-dir", type=Path)
    p.add_argument("--optimize", action="store_true"); p.add_argument("--timeout", type=int)
    a = p.parse_args(argv)
    try:
        result = compile_manifest(a.manifest, a.output_dir, a.lock, a.ndk_root, a.cache_dir, a.optimize, a.timeout)
        rendered = json.dumps(result, indent=2, ensure_ascii=False) + "\n"
        if a.output_manifest: atomic_write(a.output_manifest, rendered.encode("utf-8"))
        print(rendered, end=""); return 0
    except (OSError, ValueError, ShaderPipelineError) as e:
        print(json.dumps({"schema": OUTPUT_SCHEMA, "status": "failed", "error": str(e)}, ensure_ascii=False), file=sys.stderr)
        return 2

if __name__ == "__main__":
    raise SystemExit(main())
