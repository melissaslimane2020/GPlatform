#!/usr/bin/env python3
"""Structural preflight for the legacy key=value interchange format.

This tool does NOT validate types, schema rules, defaults, bounds, constraints,
context, or unknown keys. Typed/schema validation is performed by
ConfigurationValidator when ConfigurationService imports/loads the document.
"""
import sys
from pathlib import Path

if len(sys.argv) != 2:
    raise SystemExit(f"usage: {Path(sys.argv[0]).name} <configuration-file>")

path = Path(sys.argv[1])
seen = set()
for number, raw_line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
    line = raw_line.strip()
    if not line or line.startswith(("#", ";")):
        continue
    if "=" not in line:
        raise SystemExit(f"{path}:{number}: missing '='")
    key = line.split("=", 1)[0].strip()
    if not key:
        raise SystemExit(f"{path}:{number}: empty key")
    if key in seen:
        raise SystemExit(f"{path}:{number}: duplicate key '{key}'")
    seen.add(key)

print(f"structural preflight passed for {len(seen)} key=value entries; schema validation is not performed by this tool")
