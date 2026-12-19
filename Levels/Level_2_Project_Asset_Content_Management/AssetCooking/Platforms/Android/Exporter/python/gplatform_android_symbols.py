#!/usr/bin/env python3
"""Build and verify immutable, ABI-scoped Android native symbol manifests."""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import zipfile
from pathlib import Path, PurePosixPath


SCHEMA = "gplatform.android-native-symbol-manifest.v1"
SUPPORTED_ABIS = {"arm64-v8a", "x86_64"}


class SymbolError(RuntimeError):
    pass


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SymbolError(message)


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _elf_metadata(data: bytes, label: str) -> dict:
    """Read GNU build-id and DWARF debug-info presence without host readelf tools."""
    require(len(data) >= 52 and data[:4] == b"\x7fELF", f"{label}: not an ELF file")
    require(data[5] == 1, f"{label}: only little-endian Android ELF is supported")
    elf_class = data[4]
    if elf_class == 2:
        require(len(data) >= 64, f"{label}: truncated ELF64 header")
        machine = int.from_bytes(data[18:20], "little")
        phoff = int.from_bytes(data[32:40], "little")
        shoff = int.from_bytes(data[40:48], "little")
        phentsize = int.from_bytes(data[54:56], "little")
        phnum = int.from_bytes(data[56:58], "little")
        shentsize = int.from_bytes(data[58:60], "little")
        shnum = int.from_bytes(data[60:62], "little")
        shstrndx = int.from_bytes(data[62:64], "little")
        ph_min, sh_min = 56, 64
    elif elf_class == 1:
        machine = int.from_bytes(data[18:20], "little")
        phoff = int.from_bytes(data[28:32], "little")
        shoff = int.from_bytes(data[32:36], "little")
        phentsize = int.from_bytes(data[42:44], "little")
        phnum = int.from_bytes(data[44:46], "little")
        shentsize = int.from_bytes(data[46:48], "little")
        shnum = int.from_bytes(data[48:50], "little")
        shstrndx = int.from_bytes(data[50:52], "little")
        ph_min, sh_min = 32, 40
    else:
        raise SymbolError(f"{label}: unsupported ELF class {elf_class}")

    expected_machine = {"arm64-v8a": 183, "x86_64": 62}
    require(machine in expected_machine.values(), f"{label}: unsupported ELF machine {machine}")
    require(phentsize >= ph_min and phoff + phentsize * phnum <= len(data),
            f"{label}: invalid ELF program-header table")

    build_id = None
    for index in range(phnum):
        offset = phoff + index * phentsize
        p_type = int.from_bytes(data[offset:offset + 4], "little")
        if p_type != 4:  # PT_NOTE
            continue
        if elf_class == 2:
            note_offset = int.from_bytes(data[offset + 8:offset + 16], "little")
            note_size = int.from_bytes(data[offset + 32:offset + 40], "little")
        else:
            note_offset = int.from_bytes(data[offset + 4:offset + 8], "little")
            note_size = int.from_bytes(data[offset + 16:offset + 20], "little")
        require(note_offset + note_size <= len(data), f"{label}: PT_NOTE exceeds ELF bounds")
        cursor, end = note_offset, note_offset + note_size
        while cursor + 12 <= end:
            namesz = int.from_bytes(data[cursor:cursor + 4], "little")
            descsz = int.from_bytes(data[cursor + 4:cursor + 8], "little")
            note_type = int.from_bytes(data[cursor + 8:cursor + 12], "little")
            cursor += 12
            name_end = cursor + namesz
            desc_start = (name_end + 3) & ~3
            desc_end = desc_start + descsz
            next_note = (desc_end + 3) & ~3
            require(next_note <= end, f"{label}: malformed ELF note")
            name = data[cursor:name_end].rstrip(b"\0")
            if name == b"GNU" and note_type == 3:
                build_id = data[desc_start:desc_end].hex()
                break
            cursor = next_note
        if build_id:
            break

    debug_info = False
    if shnum:
        require(shentsize >= sh_min and shoff + shentsize * shnum <= len(data),
                f"{label}: invalid ELF section-header table")
        if elf_class == 2:
            string_offset = shoff + shstrndx * shentsize
            require(shstrndx < shnum, f"{label}: invalid section-name string-table index")
            string_data_offset = int.from_bytes(data[string_offset + 24:string_offset + 32], "little")
            string_data_size = int.from_bytes(data[string_offset + 32:string_offset + 40], "little")
        else:
            require(shstrndx < shnum, f"{label}: invalid section-name string-table index")
            string_offset = shoff + shstrndx * shentsize
            string_data_offset = int.from_bytes(data[string_offset + 16:string_offset + 20], "little")
            string_data_size = int.from_bytes(data[string_offset + 20:string_offset + 24], "little")
        require(string_data_offset + string_data_size <= len(data),
                f"{label}: section-name string table exceeds ELF bounds")
        names = data[string_data_offset:string_data_offset + string_data_size]
        for index in range(shnum):
            offset = shoff + index * shentsize
            name_offset = int.from_bytes(data[offset:offset + 4], "little")
            if name_offset >= len(names):
                continue
            end = names.find(b"\0", name_offset)
            if end < 0:
                continue
            name = names[name_offset:end]
            if name in (b".debug_info", b".zdebug_info"):
                debug_info = True
                break
    return {"machine": machine, "buildId": build_id, "hasDwarfDebugInfo": debug_info}


def _symbol_candidates(root: Path, abi: str, library: str) -> list[tuple[str, bytes]]:
    matches = []
    if root.is_dir():
        abi_root = root / abi
        if abi_root.is_dir():
            for candidate in abi_root.rglob("*"):
                if (candidate.is_file() and candidate.resolve().is_relative_to(root.resolve())
                        and candidate.name in {
                    library, library + ".dbg", library + ".sym", library + ".debug"
                }):
                    matches.append((candidate.relative_to(root).as_posix(), candidate.read_bytes()))
    elif root.is_file() and zipfile.is_zipfile(root):
        with zipfile.ZipFile(root) as archive:
            for info in archive.infolist():
                if info.is_dir():
                    continue
                parts = PurePosixPath(info.filename).parts
                if abi in parts and PurePosixPath(info.filename).name in {
                    library, library + ".dbg", library + ".sym", library + ".debug"
                }:
                    matches.append((info.filename, archive.read(info)))
    return matches


def build_manifest(libraries_root: Path, symbols_root: Path, *, variant: str,
                   source_revision: str, export_id: str,
                   artifact_sha256: str | None = None,
                   abis: list[str] | None = None,
                   toolchain: dict | None = None) -> dict:
    libraries_root = libraries_root.resolve(strict=True)
    symbols_root = symbols_root.resolve(strict=True)
    require(variant in ("debug", "profile", "release"), "Unsupported Android build variant")
    require(re.fullmatch(r"[0-9a-fA-F]{40}|[0-9a-fA-F]{64}", source_revision) is not None,
            "sourceRevision must be an exact 40- or 64-character Git revision")
    require(bool(export_id.strip()), "exportId must be non-empty")
    require(artifact_sha256 is None or re.fullmatch(r"[0-9a-f]{64}", artifact_sha256) is not None,
            "artifactSha256 must be a lowercase SHA-256 digest when supplied")

    selected_abis = (set(abis) if abis is not None else
                     {abi for abi in SUPPORTED_ABIS if (libraries_root / abi).is_dir()})
    require(selected_abis and selected_abis <= SUPPORTED_ABIS,
            "Requested ABI inventory is empty or contains an unsupported Android ABI")
    entries = []
    seen = set()
    for abi in sorted(selected_abis):
        abi_root = libraries_root / abi
        if not abi_root.is_dir():
            continue
        for library_path in sorted(abi_root.rglob("*.so")):
            require(library_path.resolve().is_relative_to(libraries_root),
                    f"Native library symlink escapes the libraries root: {library_path}")
            relative = library_path.relative_to(libraries_root).as_posix()
            require(relative.startswith(abi + "/"), f"Library escapes ABI root: {relative}")
            library_data = library_path.read_bytes()
            library_meta = _elf_metadata(library_data, relative)
            expected_machine = 183 if abi == "arm64-v8a" else 62
            require(library_meta["machine"] == expected_machine,
                    f"{relative}: ELF machine does not match ABI {abi}")
            key = (abi, library_path.name)
            require(key not in seen, f"Duplicate native library basename for {abi}: {library_path.name}")
            seen.add(key)
            candidates = _symbol_candidates(symbols_root, abi, library_path.name)
            require(len(candidates) == 1,
                    f"{relative}: expected exactly one matching symbol file, found {len(candidates)}")
            symbol_path, symbol_data = candidates[0]
            symbol_meta = _elf_metadata(symbol_data, symbol_path)
            require(bool(library_meta["buildId"]), f"{relative}: ELF GNU build-id is missing")
            require(symbol_meta["buildId"] == library_meta["buildId"],
                    f"{relative}: symbol build-id mismatch ({symbol_meta['buildId']} != {library_meta['buildId']})")
            require(symbol_meta["hasDwarfDebugInfo"],
                    f"{symbol_path}: DWARF .debug_info is missing; symbol table alone is insufficient for source-level debugging")
            entries.append({
                "abi": abi,
                "library": library_path.name,
                "libraryPath": relative,
                "librarySha256": sha256(library_data),
                "elfBuildId": library_meta["buildId"],
                "symbolsReference": symbol_path,
                "symbolsSha256": sha256(symbol_data),
                "symbolsHaveDwarfDebugInfo": True
            })
    discovered_abis = {entry["abi"] for entry in entries}
    require(discovered_abis == selected_abis,
            f"Native library ABI inventory mismatch: requested={sorted(selected_abis)}, discovered={sorted(discovered_abis)}")
    require(entries, "No Android native shared libraries were found under the ABI-scoped libraries root")
    manifest = {
        "schema": SCHEMA,
        "platform": "android",
        "sourceRevision": source_revision.lower(),
        "exportId": export_id,
        "artifactSha256": artifact_sha256,
        "toolchain": toolchain or {},
        "sourcePathPolicy": "native-cmake-file-prefix-map-requested; third-party DWARF paths not inspected",
        "variant": variant,
        "abiInventory": sorted({entry["abi"] for entry in entries}),
        "nativeArtifacts": entries,
        "integrity": "sha256-and-elf-build-id-matched",
        "debugInfoPolicy": "DWARF-debug-info-required-for-source-level-symbols",
        "absolutePathsIncluded": False
    }
    validate_instance(manifest, "gplatform-android-native-symbol-manifest.v1.schema.json", "Android native symbol manifest")
    return manifest


def verify_manifest(manifest: dict, libraries_root: Path, symbols_root: Path) -> dict:
    require(manifest.get("schema") == SCHEMA, "Unsupported native symbol manifest schema")
    rebuilt = build_manifest(
        libraries_root, symbols_root, variant=manifest["variant"],
        source_revision=manifest["sourceRevision"], export_id=manifest["exportId"],
        artifact_sha256=manifest.get("artifactSha256"),
        abis=manifest["abiInventory"], toolchain=manifest.get("toolchain", {}))
    require(rebuilt == manifest, "Native symbol manifest differs from the current binaries/symbols; refusing stale or cross-build symbols")
    return {"status": "verified", "nativeArtifactCount": len(rebuilt["nativeArtifacts"]),
            "abiInventory": rebuilt["abiInventory"], "sourceRevision": rebuilt["sourceRevision"],
            "exportId": rebuilt["exportId"]}


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Create/verify an ABI-scoped Android native symbol manifest.")
    parser.add_argument("--libraries-root", required=True, type=Path,
                        help="Directory containing <abi>/*.so native libraries.")
    parser.add_argument("--symbols-root", required=True, type=Path,
                        help="Directory containing <abi>/<library>.so[.dbg], or one AGP native-symbol ZIP.")
    parser.add_argument("--variant", choices=("debug", "profile", "release"), default="debug")
    parser.add_argument("--source-revision", required=True)
    parser.add_argument("--export-id", required=True)
    parser.add_argument("--abi", action="append", dest="abis", choices=sorted(SUPPORTED_ABIS),
                        help="ABI to include; repeat for a multi-ABI artifact. Defaults to all supported ABIs found.")
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--verify", action="store_true",
                        help="Verify the existing output manifest instead of replacing it.")
    args = parser.parse_args(argv)
    try:
        if args.verify:
            manifest = json.loads(args.output.read_text(encoding="utf-8"))
            result = verify_manifest(manifest, args.libraries_root, args.symbols_root)
            print(json.dumps(result, indent=2))
        else:
            manifest = build_manifest(args.libraries_root, args.symbols_root, variant=args.variant,
                                      source_revision=args.source_revision, export_id=args.export_id,
                                      abis=args.abis)
            args.output.parent.mkdir(parents=True, exist_ok=True)
            temporary = args.output.with_suffix(args.output.suffix + ".tmp")
            temporary.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
            temporary.replace(args.output)
            print(json.dumps({"status": "created", "manifest": str(args.output),
                              "nativeArtifactCount": len(manifest["nativeArtifacts"]),
                              "abiInventory": manifest["abiInventory"]}, indent=2))
        return 0
    except (OSError, ValueError, KeyError, zipfile.BadZipFile, SymbolError) as exc:
        print(json.dumps({"schema": SCHEMA, "status": "failed", "error": str(exc)}), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
