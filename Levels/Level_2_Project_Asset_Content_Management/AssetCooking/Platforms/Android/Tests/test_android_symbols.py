#!/usr/bin/env python3
"""Host tests for Android ELF build-id and native symbol manifest integrity."""
from __future__ import annotations

import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

EXPORTER = Path(__file__).resolve().parents[1] / "Exporter" / "python"
sys.path.insert(0, str(EXPORTER))
import gplatform_android_symbols as symbols


def elf64_with_build_id(build_id: bytes, *, machine: int = 183, dwarf: bool = True) -> bytes:
    header = bytearray(64)
    header[:7] = b"\x7fELF" + bytes((2, 1, 1))
    header[18:20] = machine.to_bytes(2, "little")
    header[32:40] = (64).to_bytes(8, "little")
    note = (4).to_bytes(4, "little") + len(build_id).to_bytes(4, "little") + (3).to_bytes(4, "little")
    note += b"GNU\0" + build_id
    note += b"\0" * ((-len(note)) % 4)
    note_offset = 120
    header[54:56] = (56).to_bytes(2, "little")
    header[56:58] = (1).to_bytes(2, "little")
    program = bytearray(56)
    program[:4] = (4).to_bytes(4, "little")
    program[8:16] = note_offset.to_bytes(8, "little")
    program[32:40] = len(note).to_bytes(8, "little")
    strings = b"\0.debug_info\0.shstrtab\0" if dwarf else b"\0.shstrtab\0"
    strings_offset = note_offset + len(note)
    data_offset = strings_offset + len(strings)
    section_offset = (data_offset + 8 + 7) & ~7
    header[40:48] = section_offset.to_bytes(8, "little")
    header[58:60] = (64).to_bytes(2, "little")
    header[60:62] = (3 if dwarf else 2).to_bytes(2, "little")
    header[62:64] = ((2 if dwarf else 1)).to_bytes(2, "little")
    sections = bytearray(64 * (3 if dwarf else 2))
    if dwarf:
        # SHT_PROGBITS .debug_info section.
        section = 64
        sections[section:section + 4] = (1).to_bytes(4, "little")
        sections[section + 4:section + 8] = (1).to_bytes(4, "little")
        sections[section + 24:section + 32] = data_offset.to_bytes(8, "little")
        sections[section + 32:section + 40] = (8).to_bytes(8, "little")
        shstr_name = 13
        shstr_section = 128
    else:
        shstr_name = 1
        shstr_section = 64
    sections[shstr_section:shstr_section + 4] = shstr_name.to_bytes(4, "little")
    sections[shstr_section + 4:shstr_section + 8] = (3).to_bytes(4, "little")
    sections[shstr_section + 24:shstr_section + 32] = strings_offset.to_bytes(8, "little")
    sections[shstr_section + 32:shstr_section + 40] = len(strings).to_bytes(8, "little")
    padding = b"\0" * (section_offset - (data_offset + 8))
    return bytes(header) + bytes(program) + note + strings + b"\0" * 8 + padding + bytes(sections)


class AndroidNativeSymbolTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.libraries = self.root / "libraries"
        self.symbols_root = self.root / "symbols"
        (self.libraries / "arm64-v8a").mkdir(parents=True)
        (self.symbols_root / "arm64-v8a").mkdir(parents=True)
        self.library = self.libraries / "arm64-v8a/libgplatform.so"
        self.symbol = self.symbols_root / "arm64-v8a/libgplatform.so"
        payload = elf64_with_build_id(b"\x11\x22\x33\x44")
        self.library.write_bytes(payload)
        self.symbol.write_bytes(payload)

    def tearDown(self):
        self.temp.cleanup()

    def manifest(self):
        return symbols.build_manifest(
            self.libraries, self.symbols_root, variant="debug",
            source_revision="a" * 40, export_id="export-test")

    def test_builds_manifest_with_matching_build_id_hashes_and_dwarf(self):
        manifest = self.manifest()
        self.assertEqual(manifest["schema"], symbols.SCHEMA)
        self.assertEqual(manifest["nativeArtifacts"][0]["elfBuildId"], "11223344")
        self.assertTrue(manifest["nativeArtifacts"][0]["symbolsHaveDwarfDebugInfo"])
        self.assertEqual(symbols.verify_manifest(manifest, self.libraries, self.symbols_root)["status"], "verified")

    def test_reads_agp_release_symbol_zip_without_extracting_it(self):
        archive_path = self.root / "native-debug-symbols.zip"
        with zipfile.ZipFile(archive_path, "w") as archive:
            archive.writestr("lib/arm64-v8a/libgplatform.so.dbg", self.symbol.read_bytes())
        manifest = symbols.build_manifest(
            self.libraries, archive_path, variant="release",
            source_revision="b" * 40, export_id="release-test",
            artifact_sha256="c" * 64, abis=["arm64-v8a"])
        self.assertEqual(manifest["nativeArtifacts"][0]["symbolsReference"],
                         "lib/arm64-v8a/libgplatform.so.dbg")
        self.assertEqual(manifest["artifactSha256"], "c" * 64)

    def test_rejects_incomplete_selected_abi_inventory(self):
        with self.assertRaisesRegex(symbols.SymbolError, "ABI inventory mismatch"):
            symbols.build_manifest(
                self.libraries, self.symbols_root, variant="debug",
                source_revision="a" * 40, export_id="export-test",
                abis=["arm64-v8a", "x86_64"])

    def test_rejects_symbol_build_id_from_another_build(self):
        self.symbol.write_bytes(elf64_with_build_id(b"\xaa\xbb\xcc\xdd"))
        with self.assertRaisesRegex(symbols.SymbolError, "build-id mismatch"):
            self.manifest()

    def test_rejects_symbol_table_without_dwarf_debug_info(self):
        self.symbol.write_bytes(elf64_with_build_id(b"\x11\x22\x33\x44", dwarf=False))
        with self.assertRaisesRegex(symbols.SymbolError, "DWARF"):
            self.manifest()

    def test_rejects_wrong_abi_machine(self):
        self.library.write_bytes(elf64_with_build_id(b"\x11\x22\x33\x44", machine=62))
        with self.assertRaisesRegex(symbols.SymbolError, "does not match ABI"):
            self.manifest()

    def test_verification_rejects_changed_binary_after_manifest_creation(self):
        manifest = self.manifest()
        self.library.write_bytes(elf64_with_build_id(b"\x55\x66\x77\x88"))
        with self.assertRaisesRegex(symbols.SymbolError, "build-id mismatch|differs"):
            symbols.verify_manifest(manifest, self.libraries, self.symbols_root)


if __name__ == "__main__":
    unittest.main(verbosity=2)
