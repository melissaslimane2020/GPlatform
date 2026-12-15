#!/usr/bin/env python3
"""Validate the simple key=value configuration interchange format."""
import sys
from pathlib import Path
p=Path(sys.argv[1])
seen=set()
for number,line in enumerate(p.read_text(encoding="utf-8").splitlines(),1):
    if not line or line.startswith("#"): continue
    if "=" not in line: raise SystemExit(f"{p}:{number}: missing '='")
    key=line.split("=",1)[0]
    if not key or key in seen: raise SystemExit(f"{p}:{number}: empty or duplicate key")
    seen.add(key)
print(f"validated {len(seen)} keys")

