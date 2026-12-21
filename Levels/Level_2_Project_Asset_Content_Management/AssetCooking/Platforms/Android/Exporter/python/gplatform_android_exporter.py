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

def validate_admob_configuration(ads, build_variant=None):
    """Validate the export-time AdMob contract without adding an SDK dependency."""
    require(isinstance(ads, dict), "ads must be an object")
    require(ads.get("provider") == "admob", "ads.provider must be admob")
    require(ads.get("sdkLine") == "next-gen", "ads.sdkLine must be next-gen")
    app_id = ads.get("appId")
    require(isinstance(app_id, str) and re.fullmatch(r"ca-app-pub-[0-9]{16}~[0-9]{10}", app_id),
            "ads.appId must be a valid AdMob application ID")
    require(type(ads.get("testMode")) is bool, "ads.testMode must be boolean")
    consent = ads.get("consent")
    require(isinstance(consent, dict) and consent.get("required") is True and consent.get("provider") == "ump",
            "AdMob exports require UMP consent before SDK initialization")
    allowed_consent_keys = {"required", "provider", "testDeviceHashedIds", "debugGeography",
                            "resetStateBeforeRequest", "tagForUnderAgeOfConsent"}
    require(set(consent) <= allowed_consent_keys, "ads.consent contains unsupported settings")
    debug_ids = consent.get("testDeviceHashedIds", [])
    require(isinstance(debug_ids, list) and
            all(isinstance(value, str) for value in debug_ids) and
            len(debug_ids) == len({value.casefold() for value in debug_ids}) and
            all(re.fullmatch(r"[A-Fa-f0-9]{32}", value) for value in debug_ids),
            "ads.consent.testDeviceHashedIds must contain unique 32-character hexadecimal UMP device hashes")
    debug_geography = consent.get("debugGeography", "disabled")
    require(debug_geography in ("disabled", "EEA", "OTHER", "REGULATED_US_STATE", "REGULATED_OTHER", "NOT_EEA"),
            "ads.consent.debugGeography must be disabled, EEA, OTHER, REGULATED_US_STATE, or REGULATED_OTHER (NOT_EEA is a deprecated alias for OTHER)")
    reset_consent = consent.get("resetStateBeforeRequest", False)
    require("tagForUnderAgeOfConsent" in consent and
            type(consent["tagForUnderAgeOfConsent"]) is bool,
            "ads.consent.tagForUnderAgeOfConsent must be explicitly set to a boolean")
    require(type(reset_consent) is bool,
            "ads.consent.resetStateBeforeRequest must be boolean")
    has_test_consent_settings = bool(debug_ids) or debug_geography != "disabled" or reset_consent
    require(not has_test_consent_settings or ads.get("testMode") is True,
            "UMP debug settings require ads.testMode=true")
    require(not has_test_consent_settings or build_variant != "release",
            "UMP debug settings and consent reset are forbidden in release exports")
    audience = ads.get("audience")
    require(isinstance(audience, dict), "ads.audience is required and must be an object")
    require(set(audience) == {"ageTreatment", "maxAdContentRating"},
            "ads.audience must explicitly provide ageTreatment and maxAdContentRating only")
    require(audience.get("ageTreatment") in ("unspecified", "child", "teen"),
            "ads.audience.ageTreatment must be unspecified, child, or teen")
    require(audience.get("maxAdContentRating") in ("G", "PG", "T", "MA"),
            "ads.audience.maxAdContentRating must be G, PG, T, or MA")
    require(not (build_variant == "release" and ads.get("testMode") is True),
            "ads.testMode must be false for release exports")
    privacy = ads.get("privacyOptions", {})
    require(isinstance(privacy, dict), "ads.privacyOptions must be an object")
    allowed_privacy_keys = {"entryPoint", "position", "style", "marginDp",
                            "backgroundColor", "textColor", "labels", "contentDescriptions"}
    require(set(privacy) <= allowed_privacy_keys, "ads.privacyOptions contains unsupported settings")
    require(privacy.get("entryPoint", "floating_button") in
            ("floating_button", "game_menu", "both"),
            "ads.privacyOptions.entryPoint must be floating_button, game_menu, or both")
    require(privacy.get("position", "top_end") in
            ("top_start", "top_end", "bottom_start", "bottom_end"),
            "ads.privacyOptions.position is unsupported")
    require(privacy.get("style", "filled") in ("text", "filled", "outlined", "icon"),
            "ads.privacyOptions.style is unsupported")
    margin = privacy.get("marginDp", 16)
    require(type(margin) is int and 0 <= margin <= 64,
            "ads.privacyOptions.marginDp must be an integer from 0 to 64")
    for color_key in ("backgroundColor", "textColor"):
        if color_key in privacy:
            require(isinstance(privacy[color_key], str) and
                    re.fullmatch(r"#[0-9A-Fa-f]{6}(?:[0-9A-Fa-f]{2})?", privacy[color_key]),
                    f"ads.privacyOptions.{color_key} must be #RRGGBB or #AARRGGBB")
    for map_key, max_length in (("labels", 64), ("contentDescriptions", 128)):
        translations = privacy.get(map_key, {})
        require(isinstance(translations, dict), f"ads.privacyOptions.{map_key} must be an object")
        for locale, value in translations.items():
            require(isinstance(locale, str) and
                    re.fullmatch(r"[a-z]{2,3}(?:-[A-Za-z0-9]{2,8})*", locale),
                    f"ads.privacyOptions.{map_key} contains an invalid locale")
            require(isinstance(value, str) and value.strip() and len(value) <= max_length,
                    f"ads.privacyOptions.{map_key}.{locale} must be non-empty and at most {max_length} characters")
    units = ads.get("adUnits")
    supported = {"banner", "adaptive_banner", "interstitial", "rewarded",
                 "rewarded_interstitial", "native", "app_open"}
    require(isinstance(units, list) and units, "ads.adUnits must be a non-empty array")
    seen = set()
    for index, unit in enumerate(units):
        label = f"ads.adUnits[{index}]"
        require(isinstance(unit, dict), f"{label} must be an object")
        unit_id, fmt = unit.get("id"), unit.get("format")
        require(isinstance(unit_id, str) and re.fullmatch(r"[A-Za-z0-9_.-]{1,96}", unit_id),
                f"{label}.id is invalid")
        require(unit_id.casefold() not in seen, f"duplicate AdMob ad unit id: {unit_id}")
        seen.add(unit_id.casefold())
        require(fmt in supported, f"{label}.format is not supported by the stable AdMob contract")
        for key in ("testUnitId", "productionUnitId"):
            value = unit.get(key)
            require(isinstance(value, str) and
                    re.fullmatch(r"ca-app-pub-[0-9]{16}/[0-9]{10}", value),
                    f"{label}.{key} must be a valid AdMob ad unit ID")
        require(unit["testUnitId"] != unit["productionUnitId"],
                f"{label} must keep test and production ad unit IDs separate")
        require(type(unit.get("enabled")) is bool, f"{label}.enabled must be boolean")
        if fmt in ("rewarded", "rewarded_interstitial"):
            reward = unit.get("reward")
            require(isinstance(reward, dict) and isinstance(reward.get("item"), str) and reward["item"].strip()
                    and type(reward.get("amount")) is int and 0 < reward["amount"] <= 2147483647,
                    f"{label} requires a positive reward amount and item")
        native = unit.get("native")
        if native is not None:
            require(fmt == "native", f"{label}.native is only valid for native ad formats")
            require(isinstance(native, dict), f"{label}.native must be an object")
            allowed_native = {"position", "visibleOnScreens", "marginDp", "paddingDp", "mediaHeightDp",
                              "showBody", "showAdvertiser", "showCallToAction", "showMedia",
                              "backgroundColor", "textColor", "accentColor", "headlineSizeSp", "bodySizeSp"}
            require(set(native) <= allowed_native, f"{label}.native contains unsupported properties")
            require(native.get("position", unit.get("placement", "bottom")) in ("top", "bottom", "center"),
                    f"{label}.native.position must be top, bottom, or center")
            screens = native.get("visibleOnScreens", [])
            require(isinstance(screens, list) and len(screens) <= 128 and
                    all(isinstance(screen, str) and screen == screen.strip() and
                    re.fullmatch(r"[A-Za-z0-9_.:/ -]{1,128}", screen) for screen in screens) and
                    len({screen.casefold() for screen in screens}) == len(screens),
                    f"{label}.native.visibleOnScreens must contain unique non-empty screen IDs")
            for dimension, default, maximum in (("marginDp", 12, 64), ("paddingDp", 12, 48),
                                                ("mediaHeightDp", 180, 480), ("headlineSizeSp", 18, 40),
                                                ("bodySizeSp", 14, 32)):
                value = native.get(dimension, default)
                require(type(value) is int and 0 <= value <= maximum,
                        f"{label}.native.{dimension} must be an integer from 0 to {maximum}")
            for flag in ("showBody", "showAdvertiser", "showCallToAction", "showMedia"):
                require(type(native.get(flag, True)) is bool, f"{label}.native.{flag} must be boolean")
            for color_key in ("backgroundColor", "textColor", "accentColor"):
                if color_key in native:
                    require(isinstance(native[color_key], str) and
                            re.fullmatch(r"#[0-9A-Fa-f]{6}(?:[0-9A-Fa-f]{2})?", native[color_key]),
                            f"{label}.native.{color_key} must be #RRGGBB or #AARRGGBB")
        banner = unit.get("banner")
        if banner is not None:
            require(fmt in ("banner", "adaptive_banner"),
                    f"{label}.banner is only valid for banner ad formats")
            require(isinstance(banner, dict), f"{label}.banner must be an object")
            require(set(banner) <= {"visibleOnScreens", "size", "position", "reserveContentSpace"},
                    f"{label}.banner contains unsupported properties")
            screens = banner.get("visibleOnScreens", [])
            require(isinstance(screens, list) and len(screens) <= 128 and
                    all(isinstance(screen, str) and screen == screen.strip() and
                    re.fullmatch(r"[A-Za-z0-9_.:/ -]{1,128}", screen) for screen in screens) and
                    len({screen.strip().casefold() for screen in screens}) == len(screens),
                    f"{label}.banner.visibleOnScreens must contain unique non-empty screen IDs")
            require(banner.get("size", "adaptive" if fmt == "adaptive_banner" else "standard") in
                    ("standard", "adaptive"), f"{label}.banner.size must be standard or adaptive")
            require(banner.get("position", unit.get("placement", "bottom")) in ("top", "bottom"),
                    f"{label}.banner.position must be top or bottom")
            require(type(banner.get("reserveContentSpace", True)) is bool,
                    f"{label}.banner.reserveContentSpace must be boolean")
        if fmt in ("interstitial", "app_open"):
            trigger = unit.get("trigger")
            require(isinstance(trigger, str) and trigger.strip(),
                    f"{label}.trigger is required")
            if fmt == "app_open":
                require(trigger in ("cold-start", "foreground-resume", "both"),
                        f"{label}.trigger must be cold-start, foreground-resume, or both")
        for key in ("placement", "trigger"):
            if key in unit:
                require(isinstance(unit[key], str) and unit[key].strip() and len(unit[key]) <= 128,
                        f"{label}.{key} must be a non-empty string of at most 128 characters")
    return True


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
    if "ads" in m:
        validate_admob_configuration(m["ads"], m.get("build", {}).get("variant"))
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
    if m["build"]["variant"] in ("profile", "release"):
        require(isinstance(m.get("sourceRevision"), str) and
                re.fullmatch(r"[0-9a-fA-F]{40}|[0-9a-fA-F]{64}", m["sourceRevision"]),
                "Profile and Release exports must pin a full sourceRevision")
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
            require(type(lib.get("sizeBytes")) is int and lib["sizeBytes"] == p.stat().st_size and lib["sizeBytes"] > 0,
                    f"native library {lib.get('name', '<unknown>')} must declare its exact non-zero sizeBytes")
            artifact_id, name, role = lib.get("artifactId"), lib.get("name"), lib.get("role")
            require(isinstance(artifact_id, str) and re.fullmatch(r"[A-Za-z0-9_.-]+", artifact_id) and artifact_id.casefold() not in artifact_ids, f"native library artifactId is invalid or duplicated for {abi}")
            artifact_ids.add(artifact_id.casefold())
            require(isinstance(name, str) and re.fullmatch(r"lib[A-Za-z0-9_.+-]+\.so", name) and p.name == name, "invalid native library name")
            require(name.casefold() not in names, f"duplicate/case-colliding native library {name} for {abi}"); names.add(name.casefold())
            target_name = re.sub(r"[^A-Za-z0-9_]", "_", name[:-3])
            require(target_name not in cmake_targets, f"native library names collide as CMake targets for {abi}: {name}")
            cmake_targets.add(target_name)
            require(isinstance(role, str) and role in ROLES and lib.get("ownerLevel") == ROLES[role], f"native library {name} has incorrect ownerLevel for role {role}")
    for abi, libs in native_map.items():
        runtime_libraries = [item for item in libs if item.get("role") == "runtime"]
        require(len(runtime_libraries) == 1 and runtime_libraries[0].get("name") == "libgplatform_runtime.so",
                f"{abi} must provide exactly one Level 6 runtime library named libgplatform_runtime.so exporting the AndroidGameSessionApi v1 contract")
        for role, expected_name in (("renderer", "libgplatform_renderer.so"), ("audio", "libgplatform_audio.so")):
            role_libraries = [item for item in libs if item.get("role") == role]
            require(len(role_libraries) <= 1 and all(item.get("name") == expected_name for item in role_libraries),
                    f"{abi} {role} host artifact must use the canonical name {expected_name}")
    shader_ids = set()
    for shader in m["shaderArtifacts"]:
        require(isinstance(shader, dict), "shader artifact entries must be objects")
        shader_id = shader.get("id")
        require(isinstance(shader_id, str) and re.fullmatch(r"[A-Za-z0-9_.-]+", shader_id) and shader_id not in (".", "..") and shader_id.casefold() not in shader_ids, "shader artifact ID is unsafe or duplicated")
        shader_ids.add(shader_id.casefold())
        require(shader.get("backend") == renderer, "shader backend does not match selected renderer")
        for key in ("id", "target", "sourceHash", "compiler", "compilerVersion"): require(bool(shader.get(key)), f"shader artifact missing {key}")
        require(isinstance(shader.get("sourceHash"), str) and DIGEST.fullmatch(shader["sourceHash"]), "shader sourceHash must be lowercase SHA-256")
        shader_path = file_at(shaders, shader, "shader artifact")
        if shader.get("backend") == "vulkan":
            require(shader_path.suffix.casefold() == ".spv", "Vulkan shader artifacts must be SPIR-V .spv files")
            require(shader.get("interfaceContractSchema") == "gplatform.shader-interface-contract.v1" and
                    isinstance(shader.get("engineShaderAbiVersion"), str) and bool(shader["engineShaderAbiVersion"]) and
                    all(isinstance(shader.get(key), str) and DIGEST.fullmatch(shader[key]) for key in
                        ("interfaceHash", "interfaceContractSha256", "compilerBinarySha256",
                         "validatorBinarySha256", "reflectorBinarySha256")) and
                    isinstance(shader.get("reflection"), dict) and
                    shader.get("spirvVersion") in ("spv1.0", "spv1.3", "spv1.4", "spv1.5", "spv1.6"),
                    "Vulkan shader artifacts must include verified Level 5 ABI/reflection/toolchain metadata")
        elif shader.get("backend") == "opengles":
            require(shader_path.suffix.casefold() == ".glsl", "OpenGL ES shader artifacts must be GLSL ES .glsl source files")
            require(shader.get("target") == "opengles3.0" and
                    shader.get("targetEnvironment") == "opengles3.0" and
                    shader.get("language") == "glsl-es" and
                    shader.get("languageVersion") == "300 es" and
                    shader.get("stage") in ("vert", "frag") and
                    shader.get("entryPoint") == "main" and
                    shader.get("validationLevel") == "source-policy-only" and
                    shader.get("runtimeCompilationRequired") is True,
                    "OpenGL ES shader artifact is missing its explicit GLSL ES 3.0 runtime-compilation contract")
        if "sizeBytes" in shader:
            require(isinstance(shader["sizeBytes"], int) and shader["sizeBytes"] == shader_path.stat().st_size,
                    "shader artifact sizeBytes does not match its file")
        if "targetEnvironment" in shader:
            require(shader["targetEnvironment"] == shader["target"], "shader target and targetEnvironment disagree")
            if shader.get("backend") == "vulkan":
                require(shader["targetEnvironment"] in ("vulkan1.0", "vulkan1.1", "vulkan1.2", "vulkan1.3"),
                        "Vulkan shader targetEnvironment is unsupported")
            elif shader.get("backend") == "opengles":
                require(shader["targetEnvironment"] == "opengles3.0",
                        "OpenGL ES shader targetEnvironment is unsupported")
        if "spirvVersion" in shader:
            require(shader["spirvVersion"] in ("spv1.0", "spv1.3", "spv1.4", "spv1.5", "spv1.6"),
                    "shader SPIR-V version is unsupported")
        if "stage" in shader:
            require(shader["stage"] in ("vert", "frag", "comp", "geom", "tesc", "tese", "mesh", "task"),
                    "shader stage is unsupported")
        if "entryPoint" in shader:
            require(isinstance(shader["entryPoint"], str) and re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", shader["entryPoint"]),
                    "shader entryPoint is invalid")
        for digest_key in ("interfaceHash", "buildKey", "compilerBinarySha256",
                           "validatorBinarySha256", "reflectorBinarySha256", "optimizerBinarySha256"):
            if digest_key in shader:
                require(isinstance(shader[digest_key], str) and DIGEST.fullmatch(shader[digest_key]),
                        f"shader {digest_key} must be lowercase SHA-256")
        if "dependencyHashes" in shader:
            require(isinstance(shader["dependencyHashes"], dict) and
                    all(isinstance(k, str) and isinstance(v, str) and DIGEST.fullmatch(v)
                        for k, v in shader["dependencyHashes"].items()),
                    "shader dependencyHashes must map relative paths to SHA-256 values")
            for dependency_path in shader["dependencyHashes"]:
                relative(dependency_path, "shader dependency path")
        if "requiredCapabilities" in shader:
            require(isinstance(shader["requiredCapabilities"], list) and
                    all(isinstance(value, str) and value for value in shader["requiredCapabilities"]) and
                    len(shader["requiredCapabilities"]) == len(set(shader["requiredCapabilities"])),
                    "shader requiredCapabilities must be a unique string array")
        if "defines" in shader:
            require(isinstance(shader["defines"], dict) and
                    all(isinstance(k, str) and re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", k) and
                        isinstance(v, (str, int, bool)) for k, v in shader["defines"].items()),
                    "shader defines must map valid macro names to scalar values")
        if "reflection" in shader:
            require(isinstance(shader["reflection"], dict), "shader reflection must be an object")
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

def validate_runtime_manifest(manifest):
    validate_instance(manifest, "gplatform-android-runtime-manifest.v1.schema.json", "Android runtime manifest")
    require(isinstance(manifest, dict) and manifest.get("schema") == "gplatform.android-runtime-manifest.v1",
            "runtime manifest schema must be gplatform.android-runtime-manifest.v1")
    required = ("exportId", "project", "entrySceneId", "runtimeApiVersion", "renderer",
                "android", "androidHost", "nativeLibraries", "assets", "contentDocuments",
                "shaderArtifacts", "integration")
    for key in required:
        require(key in manifest, f"runtime manifest is missing {key}")
    require(isinstance(manifest["exportId"], str) and manifest["exportId"], "runtime exportId is invalid")
    require(isinstance(manifest["project"], dict) and
            all(isinstance(manifest["project"].get(key), str) and manifest["project"][key]
                for key in ("id", "name", "version")), "runtime project identity is incomplete")
    require(isinstance(manifest["entrySceneId"], str) and manifest["entrySceneId"],
            "runtime entrySceneId is missing")
    require(isinstance(manifest["runtimeApiVersion"], str) and manifest["runtimeApiVersion"],
            "runtimeApiVersion is missing")
    renderer = manifest["renderer"]
    require(isinstance(renderer, dict) and renderer.get("backend") in ("vulkan", "opengles"),
            "runtime renderer backend is invalid")
    require(isinstance(renderer.get("requiredCapabilities"), list) and
            all(isinstance(value, str) and value for value in renderer["requiredCapabilities"]) and
            len(renderer["requiredCapabilities"]) == len(set(renderer["requiredCapabilities"])),
            "runtime renderer requiredCapabilities is invalid")
    host = manifest["androidHost"]
    require(isinstance(host, dict) and type(host.get("abiVersion")) is int and host.get("abiVersion") == 1 and
            type(host.get("assetProviderApiVersion")) is int and host.get("assetProviderApiVersion") == 1 and
            host.get("runtimeLibrary") == "libgplatform_runtime.so" and
            isinstance(host.get("gameActivityVersion"), str) and host["gameActivityVersion"] and
            host.get("runtimeManifestProviderPath") == "gplatform-runtime-manifest.json",
            "runtime Android host contract is incomplete or unsupported")
    require(isinstance(manifest["android"], dict) and
            PACKAGE.fullmatch(str(manifest["android"].get("applicationId", ""))) is not None and
            isinstance(manifest["android"].get("abis"), list) and bool(manifest["android"]["abis"]) and
            all(isinstance(abi, str) and abi in ("arm64-v8a", "armeabi-v7a", "x86", "x86_64")
                for abi in manifest["android"]["abis"]) and
            len(manifest["android"]["abis"]) == len(set(manifest["android"]["abis"])) and
            isinstance(manifest["nativeLibraries"], dict) and
            isinstance(manifest["assets"], dict) and
            isinstance(manifest["contentDocuments"], list) and
            isinstance(manifest["shaderArtifacts"], list) and
            isinstance(manifest["integration"], dict),
            "runtime manifest section types are invalid")

    shader_ids = set()
    for index, shader in enumerate(manifest["shaderArtifacts"]):
        require(isinstance(shader, dict), f"runtime shader artifact {index} must be an object")
        shader_id = shader.get("id")
        require(isinstance(shader_id, str) and re.fullmatch(r"[A-Za-z0-9_.-]{1,128}", shader_id) and
                shader_id not in (".", "..") and shader_id.casefold() not in shader_ids,
                f"runtime shader artifact {index} has an unsafe or duplicate ID")
        shader_ids.add(shader_id.casefold())
        backend = shader.get("backend")
        require(backend == renderer["backend"], f"runtime shader {shader_id} backend differs from renderer")
        for key in ("target", "targetEnvironment", "compiler", "compilerVersion", "path"):
            require(isinstance(shader.get(key), str) and shader[key],
                    f"runtime shader {shader_id} is missing {key}")
        require(shader["target"] == shader["targetEnvironment"],
                f"runtime shader {shader_id} target and targetEnvironment disagree")
        for key in ("sourceHash", "sha256"):
            require(isinstance(shader.get(key), str) and DIGEST.fullmatch(shader[key]),
                    f"runtime shader {shader_id} has an invalid {key}")
        require(type(shader.get("sizeBytes")) is int and 1 <= shader["sizeBytes"] <= 16 * 1024 * 1024,
                f"runtime shader {shader_id} has an invalid sizeBytes")
        require(isinstance(shader.get("requiredCapabilities"), list) and
                all(isinstance(value, str) and value for value in shader["requiredCapabilities"]) and
                len(shader["requiredCapabilities"]) == len(set(shader["requiredCapabilities"])),
                f"runtime shader {shader_id} has invalid requiredCapabilities")
        suffix = ".spv" if backend == "vulkan" else ".glsl"
        source_path = shader.get("sourcePath")
        require(isinstance(source_path, str) and source_path and not source_path.startswith("/")
                and "\\" not in source_path and all(part not in ("", ".", "..") for part in source_path.split("/")),
                f"runtime shader {shader_id} has an unsafe or missing sourcePath")
        expected_path = "shaders/" + source_path
        require(shader.get("path") == expected_path and shader["path"].endswith(suffix),
                f"runtime shader {shader_id} path must be exactly {expected_path}")
        if backend == "vulkan":
            require(shader["target"] in ("vulkan1.0", "vulkan1.1", "vulkan1.2", "vulkan1.3") and
                    shader.get("spirvVersion") in ("spv1.0", "spv1.3", "spv1.4", "spv1.5", "spv1.6") and
                    shader.get("stage") in ("vert", "frag", "comp", "geom", "tesc", "tese", "mesh", "task") and
                    isinstance(shader.get("entryPoint"), str) and
                    re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", shader["entryPoint"]) and
                    shader.get("interfaceContractSchema") == "gplatform.shader-interface-contract.v1" and
                    isinstance(shader.get("engineShaderAbiVersion"), str) and
                    1 <= len(shader["engineShaderAbiVersion"]) <= 64 and
                    isinstance(shader.get("reflection"), dict) and shader["sizeBytes"] >= 20 and
                    shader["sizeBytes"] % 4 == 0,
                    f"runtime Vulkan shader {shader_id} is missing valid SPIR-V/Level 5 ABI metadata")
            for key in ("interfaceHash", "interfaceContractSha256", "compilerBinarySha256",
                        "validatorBinarySha256", "reflectorBinarySha256"):
                require(isinstance(shader.get(key), str) and DIGEST.fullmatch(shader[key]),
                        f"runtime Vulkan shader {shader_id} has an invalid {key}")
        else:
            require(shader["target"] == "opengles3.0" and
                    shader.get("language") == "glsl-es" and
                    shader.get("languageVersion") == "300 es" and
                    shader.get("stage") in ("vert", "frag") and
                    shader.get("entryPoint") == "main" and
                    shader.get("validationLevel") == "source-policy-only" and
                    shader.get("runtimeCompilationRequired") is True,
                    f"runtime GLES shader {shader_id} violates the source-only/runtime-compile contract")
    return True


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
        runtime_contract_root = repository_root / "Levels/Level_6_Game_Runtime_and_Execution/AndroidGameRuntime/include/GPlatform/Runtime/Android"
        runtime_include = cpp / "include/GPlatform/Runtime/Android"
        runtime_include.mkdir(parents=True, exist_ok=True)
        for header_name in ("AndroidLifecycleState.hpp", "AndroidHostCoordinator.hpp", "AndroidGameSessionApi.h", "AndroidAdsRuntime.hpp", "AndroidAdsJniBridge.hpp"):
            source_header = runtime_contract_root / header_name
            require(source_header.is_file(), f"Level 6 Android runtime contract header is missing: {header_name}")
            shutil.copy2(source_header, runtime_include / header_name)
        abis = ", ".join(json.dumps(x) for x in m["android"]["abis"])
        write(stage / "settings.gradle.kts", 'pluginManagement { repositories { google() } }\ndependencyResolutionManagement { repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS); repositories { google(); mavenCentral() } }\nrootProject.name = "GPlatformExport"\ninclude(":app")\n')
        write(stage / "build.gradle.kts", f'plugins {{ id("com.android.application") version "{m["android"]["toolchain"]["agp"]}" apply false }}\n')
        write(stage / "gradle.properties", "org.gradle.jvmargs=-Xmx3g -Dfile.encoding=UTF-8\norg.gradle.parallel=true\norg.gradle.caching=true\nandroid.useAndroidX=true\nandroid.nonTransitiveRClass=true\nandroid.prefabVersion=2.0.0\n")
        sdk = m["android"]["sdkPolicy"]; tool = m["android"]["toolchain"]
        signing_block = ""
        if m["build"]["signingPolicy"] == "external":
            signing_block = '''\nsigningConfigs {\n create("gplatformExternal") {\n  storeFile = file(System.getenv("GPLATFORM_ANDROID_KEYSTORE") ?: "UNCONFIGURED_GPLATFORM_ANDROID_KEYSTORE")\n  storePassword = System.getenv("GPLATFORM_ANDROID_KEYSTORE_PASSWORD") ?: ""\n  keyAlias = System.getenv("GPLATFORM_ANDROID_KEY_ALIAS") ?: ""\n  keyPassword = System.getenv("GPLATFORM_ANDROID_KEY_PASSWORD") ?: ""\n }\n}\n'''
        release_signing = 'signingConfig = signingConfigs.getByName("gplatformExternal")' if m["build"]["signingPolicy"] == "external" else "signingConfig = null" if m["build"]["signingPolicy"] == "unsigned" else ""
        profile_signing = 'signingConfig = signingConfigs.getByName("debug")' if m["build"]["signingPolicy"] == "debug" else release_signing
        lock = load_lock()
        locked_activity = lock["gameActivity"]
        test_runner = 'testInstrumentationRunner = "android.test.InstrumentationTestRunner"' if "ads" in m else ""
        dependency_lines = [f'implementation("{locked_activity["group"]}:{locked_activity["artifact"]}:{locked_activity["version"]}")']
        if "ads" in m:
            require(isinstance(lock.get("admob"), dict), "Android toolchain lock does not pin the AdMob SDK and UMP versions.")
            locked_admob = lock["admob"]
            dependency_lines.extend([
                f'implementation("com.google.android.libraries.ads.mobile.sdk:ads-mobile-sdk:{locked_admob["gmaNextGenSdk"]}")',
                f'implementation("com.google.android.ump:user-messaging-platform:{locked_admob["umpSdk"]}")',
            ])
        write(app / "build.gradle.kts", f'''plugins {{ id("com.android.application") }}
android {{
 namespace = "{package}"
 compileSdk = {sdk["compileSdk"]}
 buildToolsVersion = "{load_lock()["sdk"]["buildTools"]}"
 defaultConfig {{
  applicationId = "{package}"
  minSdk = {sdk["minSdk"]}
  targetSdk = {sdk["targetSdk"]}
   {test_runner}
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
  create("profile") {{ initWith(getByName("release")); isDebuggable = false; matchingFallbacks += listOf("debug", "release"); externalNativeBuild {{ cmake {{ cppFlags += "-DGPLATFORM_GPU_PROFILING=1" }} }}; {profile_signing} }}
 }}
}}
dependencies {{ {chr(10).join(dependency_lines)} }}
''')
        perms = "\n".join(f' <uses-permission android:name="{html.escape(x, quote=True)}" />' for x in m["android"].get("permissions", []))
        feats = "\n".join(f' <uses-feature android:name="{html.escape(x["name"], quote=True)}" android:required="{str(x["required"]).lower()}" />' for x in m["android"].get("features", []))
        ads_app_id = m["ads"]["appId"] if "ads" in m else ""
        ads_metadata = f'  <meta-data android:name="com.google.android.gms.ads.APPLICATION_ID" android:value="{ads_app_id}" />\n' if ads_app_id else ""
        write(app / "src/main/AndroidManifest.xml", f'''<manifest xmlns:android="http://schemas.android.com/apk/res/android">
{perms}
{feats}
<application android:allowBackup="false" android:hasCode="true" android:label="{html.escape(m["project"]["name"], quote=True)}">
{ads_metadata}  <activity android:name=".GPlatformGameActivity" android:exported="true" android:configChanges="orientation|keyboardHidden|screenSize|smallestScreenSize|uiMode">
   <meta-data android:name="android.app.lib_name" android:value="gplatform_android_game" />
   <intent-filter><action android:name="android.intent.action.MAIN"/><category android:name="android.intent.category.LAUNCHER"/></intent-filter>
  </activity>
 </application>
</manifest>
''')
        profile_manifest = app / "src/profile/AndroidManifest.xml"
        write(profile_manifest, '''<manifest xmlns:android="http://schemas.android.com/apk/res/android">
 <application>
  <profileable android:shell="true" />
 </application>
</manifest>
''')
        activity_on_create = ""
        if "ads" in m:
            bridge_template = template_root / "app/src/main/java/com/gplatform/exportedgame/GPlatformAdMobBridge.java.in"
            require(bridge_template.is_file(), "AdMob Java bridge template is missing.")
            bridge_source = bridge_template.read_text(encoding="utf-8")
            bridge_source = bridge_source.replace("__GPLATFORM_PACKAGE__", package).replace("__GPLATFORM_ADMOB_APP_ID__", m["ads"]["appId"]).replace("__GPLATFORM_AD_UNITS_JSON__", json.dumps(json.dumps(m["ads"], separators=(",", ":"), ensure_ascii=False))).replace("__GPLATFORM_DEBUG_SETTINGS_ALLOWED__", str(m["build"]["variant"] != "release").lower())
            require("__GPLATFORM_" not in bridge_source, "AdMob Java bridge template contains unresolved placeholders.")
            write(java_dir / "GPlatformAdMobBridge.java", bridge_source)
            activity_on_create = """
 @Override protected void onCreate(android.os.Bundle savedInstanceState) {
  super.onCreate(savedInstanceState);
  GPlatformAdMobBridge.configure();
  GPlatformAdMobBridge.initialize(this);
 }
 @Override public void onConfigurationChanged(android.content.res.Configuration newConfig) {
  super.onConfigurationChanged(newConfig);
  GPlatformAdMobBridge.onActivityConfigurationChanged(this);
 }
 @Override protected void onDestroy() {
  GPlatformAdMobBridge.onActivityDestroyed(this);
  super.onDestroy();
 }
"""
        write(java_dir / "GPlatformGameActivity.java", f'''package {package};
import com.google.androidgamesdk.GameActivity;
public final class GPlatformGameActivity extends GameActivity {{
 static {{ System.loadLibrary("gplatform_android_game"); }}
 {activity_on_create}
}}
''')

        if "ads" in m:
            test_java_dir = app / "src/androidTest/java" / package.replace(".", "/")
            test_java_dir.mkdir(parents=True, exist_ok=True)
            write(app / "src/androidTest/AndroidManifest.xml", f'''<manifest xmlns:android="http://schemas.android.com/apk/res/android">
 <application>
  <activity android:name="{package}.PrivacyOptionsTestActivity" android:exported="false" />
 </application>
</manifest>
''')
            write(test_java_dir / "PrivacyOptionsTestActivity.java", """package __PACKAGE__;

import android.app.Activity;
import android.os.Bundle;
import android.widget.FrameLayout;

public final class PrivacyOptionsTestActivity extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        GPlatformAdMobBridge.configure();
        setContentView(new FrameLayout(this));
    }
}
""".replace("__PACKAGE__", package))

            write(test_java_dir / "BannerPresentationPolicyTest.java", """package __PACKAGE__;

import android.test.InstrumentationTestCase;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashSet;

public final class BannerPresentationPolicyTest extends InstrumentationTestCase {
    public void testEmptyAllowListKeepsLegacyAllScreensBehavior() {
        assertTrue(GPlatformAdMobBridge.bannerScreenMatches(
                Collections.<String>emptySet(), "MainMenu"));
        assertTrue(GPlatformAdMobBridge.bannerScreenMatches(null, "Gameplay"));
    }

    public void testConfiguredAllowListSelectsOnlyMatchingGameScreens() {
        HashSet<String> screens = new HashSet<>(Arrays.asList("MainMenu", "Gameplay"));
        assertTrue(GPlatformAdMobBridge.bannerScreenMatches(screens, "MainMenu"));
        assertTrue(GPlatformAdMobBridge.bannerScreenMatches(screens, "Gameplay"));
        assertFalse(GPlatformAdMobBridge.bannerScreenMatches(screens, "Settings"));
        assertFalse(GPlatformAdMobBridge.bannerScreenMatches(screens, ""));
    }
}
""".replace("__PACKAGE__", package))
            write(test_java_dir / "PrivacyOptionsAccessibilityTest.java", """package __PACKAGE__;

import android.app.Activity;
import android.content.Intent;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.Button;
import android.widget.FrameLayout;
import android.test.InstrumentationTestCase;
import java.lang.reflect.Field;
import org.json.JSONObject;
import com.google.android.ump.ConsentDebugSettings;
import com.google.android.ump.ConsentInformation;

public final class PrivacyOptionsAccessibilityTest extends InstrumentationTestCase {
    private Activity launchTestActivity() {
        Intent intent = new Intent();
        intent.setClassName(getInstrumentation().getContext(),
                "__PACKAGE__.PrivacyOptionsTestActivity");
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        return getInstrumentation().startActivitySync(intent);
    }

    private Button findPrivacyButton(View view) {
        if (view instanceof Button && "gplatform.privacy.options".equals(view.getTag()))
            return (Button) view;
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); ++i) {
                Button found = findPrivacyButton(group.getChildAt(i));
                if (found != null) return found;
            }
        }
        return null;
    }

    private Button attachPrivacyButton(Activity activity) throws Exception {
        Field required = GPlatformAdMobBridge.class.getDeclaredField("privacyOptionsRequired");
        required.setAccessible(true);
        required.setBoolean(null, true);
        getInstrumentation().runOnMainSync(() -> {
            GPlatformAdMobBridge.onActivityConfigurationChanged(activity);
            GPlatformAdMobBridge.setRuntimeResumed(true);
        });
        getInstrumentation().waitForIdleSync();
        return findPrivacyButton((View) activity.findViewById(android.R.id.content));
    }

    public void testPrivacyButtonExposesAccessibleNameAndActivation() throws Exception {
        Activity activity = launchTestActivity();
        try {
            Button button = attachPrivacyButton(activity);
            assertNotNull("privacy entry point is attached to the Activity window", button);
            assertTrue("button is focusable", button.isFocusable());
            assertTrue("button is clickable", button.isClickable());
            assertTrue("button participates in accessibility", button.isImportantForAccessibility());
            assertTrue("touch target is at least 48dp high",
                    button.getMinimumHeight() >= Math.round(48 * activity.getResources()
                            .getDisplayMetrics().density));
            assertNotNull("accessible description is present", button.getContentDescription());
            assertTrue(button.getContentDescription().toString().trim().length() > 0);
            AccessibilityNodeInfo node = button.createAccessibilityNodeInfo();
            assertNotNull(node.getContentDescription());
            assertTrue("accessibility node exposes click action", node.isClickable());
            assertTrue("accessibility activation reaches the click listener",
                    button.performAccessibilityAction(AccessibilityNodeInfo.ACTION_CLICK, null));
        } finally {
            activity.finish();
            getInstrumentation().waitForIdleSync();
        }
    }

    public void testResizeAndActivityRecreationRebindPrivacyButton() throws Exception {
        Activity first = launchTestActivity();
        Button firstButton = attachPrivacyButton(first);
        assertNotNull(firstButton);
        FrameLayout firstRoot = first.findViewById(android.R.id.content);
        getInstrumentation().runOnMainSync(() ->
                firstRoot.layout(0, 0, Math.max(1, firstRoot.getWidth()) + 80,
                        Math.max(1, firstRoot.getHeight()) + 60));
        assertSame("window resize preserves the attached entry point", firstRoot, firstButton.getParent());

        getInstrumentation().runOnMainSync(() -> GPlatformAdMobBridge.onActivityDestroyed(first));
        getInstrumentation().waitForIdleSync();
        assertNull("destroyed Activity releases its button", firstButton.getParent());
        first.finish();
        getInstrumentation().waitForIdleSync();

        Activity recreated = launchTestActivity();
        try {
            Button recreatedButton = attachPrivacyButton(recreated);
            assertNotNull("recreated Activity receives a new entry point", recreatedButton);
            assertSame(recreated.findViewById(android.R.id.content), recreatedButton.getParent());
        } finally {
            recreated.finish();
            getInstrumentation().waitForIdleSync();
        }
    }

    public void testConsentStatusClassificationCoversUnknownRequiredAndNotRequired() {
        assertEquals("UNKNOWN", GPlatformAdMobBridge.consentStatusName(
                ConsentInformation.ConsentStatus.UNKNOWN));
        assertEquals("REQUIRED", GPlatformAdMobBridge.consentStatusName(
                ConsentInformation.ConsentStatus.REQUIRED));
        assertEquals("NOT_REQUIRED", GPlatformAdMobBridge.consentStatusName(
                ConsentInformation.ConsentStatus.NOT_REQUIRED));
        assertEquals("OBTAINED", GPlatformAdMobBridge.consentStatusName(
                ConsentInformation.ConsentStatus.OBTAINED));
        assertFalse(GPlatformAdMobBridge.consentStatusNormallyAllowsAds(
                ConsentInformation.ConsentStatus.UNKNOWN));
        assertFalse(GPlatformAdMobBridge.consentStatusNormallyAllowsAds(
                ConsentInformation.ConsentStatus.REQUIRED));
        assertTrue(GPlatformAdMobBridge.consentStatusNormallyAllowsAds(
                ConsentInformation.ConsentStatus.NOT_REQUIRED));
        assertTrue(GPlatformAdMobBridge.consentStatusNormallyAllowsAds(
                ConsentInformation.ConsentStatus.OBTAINED));
    }

    public void testUmpDebugGeographyMappingCoversCurrentTestRegions() {
        assertEquals(ConsentDebugSettings.DebugGeography.DEBUG_GEOGRAPHY_EEA,
                GPlatformAdMobBridge.consentDebugGeography("EEA"));
        assertEquals(ConsentDebugSettings.DebugGeography.DEBUG_GEOGRAPHY_OTHER,
                GPlatformAdMobBridge.consentDebugGeography("OTHER"));
        assertEquals(ConsentDebugSettings.DebugGeography.DEBUG_GEOGRAPHY_REGULATED_US_STATE,
                GPlatformAdMobBridge.consentDebugGeography("REGULATED_US_STATE"));
        assertEquals(ConsentDebugSettings.DebugGeography.DEBUG_GEOGRAPHY_REGULATED_OTHER,
                GPlatformAdMobBridge.consentDebugGeography("REGULATED_OTHER"));
        assertEquals(-1, GPlatformAdMobBridge.consentDebugGeography("disabled"));
    }

    public void testPrivacyOptionsAvailabilityTracksUmpRequirementState() throws Exception {
        Field required = GPlatformAdMobBridge.class.getDeclaredField("privacyOptionsRequired");
        required.setAccessible(true);
        required.setBoolean(null, false);
        assertFalse(GPlatformAdMobBridge.isPrivacyOptionsRequired());
        required.setBoolean(null, true);
        assertTrue(GPlatformAdMobBridge.isPrivacyOptionsRequired());
        required.setBoolean(null, false);
    }

    public void testGameMenuModeDoesNotCreateFloatingPrivacyControl() throws Exception {
        Activity activity = launchTestActivity();
        Field configField = GPlatformAdMobBridge.class.getDeclaredField("privacyOptionsConfig");
        configField.setAccessible(true);
        Object originalConfig = configField.get(null);
        try {
            JSONObject menuConfig = new JSONObject();
            menuConfig.put("entryPoint", "game_menu");
            configField.set(null, menuConfig);
            Button button = attachPrivacyButton(activity);
            assertNull("game-menu mode leaves the game Settings menu as the entry point", button);
        } finally {
            configField.set(null, originalConfig);
            activity.finish();
            getInstrumentation().waitForIdleSync();
        }
    }
}
""".replace("__PACKAGE__", package))
        host_template = template_root / "app/src/main/cpp/GameActivityHost.cpp"
        require(host_template.is_file(), "Level 2 GameActivity host template is missing.")
        shutil.copy2(host_template, cpp / "GameActivityHost.cpp")

        cmake = ['cmake_minimum_required(VERSION 3.22.1)', 'project(GPlatformExport LANGUAGES C CXX)', 'if(NOT ANDROID)', ' message(FATAL_ERROR "Use the Android NDK CMake toolchain")', 'endif()', 'find_package(game-activity REQUIRED CONFIG)', 'add_library(gplatform_android_game SHARED GameActivityHost.cpp AndroidAssetProvider.cpp)', 'target_compile_features(gplatform_android_game PRIVATE cxx_std_20)', 'target_compile_options(gplatform_android_game PRIVATE -Wall -Wextra -Wpedantic)', 'target_include_directories(gplatform_android_game PRIVATE include)', 'target_link_options(gplatform_android_game PRIVATE "-Wl,-z,max-page-size=16384" "-Wl,-u,Java_com_google_androidgamesdk_GameActivity_initializeNativeCode")', 'target_link_libraries(gplatform_android_game PRIVATE game-activity::game-activity_static android log dl)']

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
            src = file_at(shaders, shader, "shader"); dst = asset_dir / "shaders" / Path(*relative(shader["path"], "shader.path").parts)
            dst.parent.mkdir(parents=True, exist_ok=True); shutil.copy2(src, dst)
            source_path = Path(*relative(shader["path"], "shader.path").parts).as_posix()
            shader_manifest.append({k: v for k, v in shader.items() if k not in ("path", "sha256")} | {"sourcePath": source_path, "path": "shaders/" + source_path, "sha256": shader["sha256"]})
        runtime_assets = [dict(item, packagedPath="assets/" + item["path"]) for item in m["assets"]["dependencies"]]
        runtime_documents = [dict(item, packagedPath="project/" + item["path"]) for item in m["contentDocuments"]]
        runtime_native = {abi: [dict(lib, packagedPath="jniLibs/" + abi + "/" + lib["name"]) for lib in libs] for abi, libs in m["nativeLibraries"].items()}
        runtime_manifest = {"schema": "gplatform.android-runtime-manifest.v1", "exportId": m["exportId"], "project": m["project"], "entrySceneId": m["game"]["entrySceneId"], "runtimeApiVersion": m["runtime"]["apiVersion"], "renderer": m["renderer"], "android": {"applicationId": package, "abis": m["android"]["abis"]}, "androidHost": {"abiVersion": 1, "assetProviderApiVersion": 1, "runtimeLibrary": "libgplatform_runtime.so", "gameActivityVersion": locked_activity["version"], "runtimeManifestProviderPath": "gplatform-runtime-manifest.json"}, "nativeLibraries": runtime_native, "assets": {"dependencyClosureSha256": m["assets"]["dependencyClosureSha256"], "dependencies": runtime_assets}, "contentDocuments": runtime_documents, "shaderArtifacts": shader_manifest, "integration": m["integration"]}
        if "ads" in m:
            runtime_manifest["ads"] = m["ads"]
        validate_runtime_manifest(runtime_manifest)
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
        report = {"schema": "gplatform.android-project-generation-report.v1", "status": "generated", "exportId": m["exportId"], "projectId": m["project"]["id"], "output": str(output), "abis": m["android"]["abis"], "rendererBackend": m["renderer"]["backend"], "buildVariant": m["build"]["variant"], "gradleTask": "assemble" + m["build"]["variant"].capitalize(), "signingPolicy": m["build"]["signingPolicy"], "signingReady": signing_ready, "signingDiagnostic": signing_diagnostic, "assetCount": len(m["assets"]["dependencies"]), "shaderCount": len(shader_manifest), "gradleWrapperStatus": wrapper, "gradleWrapperDiagnostic": wrapper_message, "gradleWrapperSource": "official-verified-artifact", "gradleWrapperJarSha256": wrapper_info["jarSha256"], "gradleDistributionSha256": wrapper_info["distributionSha256"], "toolchain": toolchain_report(m, stage), "integrationReady": not missing, "missingNativeIntegrationRoles": missing, "missingNativeIntegrationRolesByAbi": missing_by_abi, "androidHostAbiVersion": 1, "gameActivityVersion": locked_activity["version"], "playableRuntimeReady": False, "playableRuntimeDiagnostic": "Generation is not proof of a device session. The host requires libgplatform_runtime.so implementing AndroidGameSessionApi v1; this repository does not yet provide the game-specific runtime implementation, and Level 5 Android presentation is still a surface clear rather than scene rendering."}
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
