#!/usr/bin/env python3
"""Level 1 focused, repository-wide missing-file inventory."""
import argparse,re,subprocess,sys,tempfile
from pathlib import Path,PurePosixPath
from collections import defaultdict
ROOT=Path(__file__).resolve().parents[2]
L1="Levels/Level_1_Foundation"
TEXT={".c",".cc",".cpp",".cxx",".h",".hh",".hpp",".hxx",".cmake",".txt",".md",".rst",".yml",".yaml",".json",".py",".sh",".ps1",".bat",".xml",".in",".props",".targets",".toml",".ini",".cfg",".gradle",".java",".kt",".cs"}
SRC={".c",".cc",".cpp",".cxx"}; HDR={".h",".hh",".hpp",".hxx"}
CM=re.compile(r"(?is)\b(add_subdirectory|include|configure_file|target_sources|add_library|add_executable|add_custom_command|add_custom_target)\s*\((.*?)\)")
TOK=re.compile(r'"([^"]+)"|([^\s()]+)')
INC=re.compile(r'(?m)^\s*#\s*include\s*([<"])([^>"]+)[>"]')
PATH=re.compile(r"(?<![A-Za-z0-9_./-])((?:Levels|include|src|tests|test|apps|tools|platforms|cmake)/[A-Za-z0-9_./+@-]+\.(?:c|cc|cpp|cxx|h|hh|hpp|hxx|cmake|txt|md|rst|yml|yaml|json|py))")
TEST=re.compile(r"(^|/)(tests?|Tests?)(/|$)")
def tracked(root):
 r=subprocess.run(["git","ls-files","-z"],cwd=root,check=True,stdout=subprocess.PIPE)
 return sorted({x.decode("utf-8","surrogateescape").replace("\\","/") for x in r.stdout.split(b"\0") if x})
def norm(x):
 x=x.strip().replace("\\","/").removeprefix("./")
 return None if not x or "$" in x or x.startswith(("/","../","http:","https:")) else x
def exists(x,origin,files,root):
 x=norm(x)
 if x is None:return True
 opts={x,(PurePosixPath(origin).parent/PurePosixPath(x)).as_posix()}
 if x.startswith("GPlatform/"):opts.update(p for p in files if p.endswith("/include/"+x) or p.endswith("/"+x))
 return any(p in files or (root/p).exists() for p in opts)
def refs_for(root,files):
 refs=defaultdict(set); warnings=[]
 for name in files:
  p=root/name
  if PurePosixPath(name).suffix.lower() not in TEXT and p.name not in {"CMakeLists.txt","Makefile","Dockerfile"}:continue
  try:
   raw=p.read_bytes()
   if b"\0" in raw:continue
   s=raw.decode("utf-8")
  except UnicodeDecodeError:continue
  except OSError as e:warnings.append(f"{name}: {e}");continue
  suf=p.suffix.lower()
  if p.name=="CMakeLists.txt" or suf==".cmake":
   for m in CM.finditer(s):
    cmd=m.group(1).lower(); vals=[a or b for a,b in TOK.findall(re.sub(r"(?m)#.*$","",m.group(2)))]
    if not vals:continue
    if cmd=="add_subdirectory":
     v=norm(vals[0])
     if v:refs[v.rstrip("/")+"/CMakeLists.txt"].add((name,cmd))
    elif cmd=="include":
     v=norm(vals[0])
     if v and v.upper()!="OPTIONAL":
      if not PurePosixPath(v).suffix:v+=".cmake"
      refs[v].add((name,cmd))
    elif cmd=="configure_file":
     for z in vals[:2]:
      v=norm(z)
      if v:refs[v].add((name,cmd))
    else:
     for z in vals:
      v=norm(z)
      if v and PurePosixPath(v).suffix.lower() in SRC|HDR:refs[v].add((name,cmd))
  if suf in SRC|HDR:
   for delim,h in INC.findall(s):
    if delim=='"' or h.startswith("GPlatform/"):refs[h].add((name,"include"))
  for z in PATH.findall(s):
   v=norm(z)
   if v:refs[v].add((name,"path-reference"))
 return refs,warnings
def l1_candidates(files):
 subset=[p for p in files if p.startswith(L1+"/")]
 systems=sorted({"/".join(p.split("/")[:3]) for p in subset if len(p.split("/"))>=4})
 out=[]
 for system in systems:
  own=[p for p in subset if p.startswith(system+"/")]
  src=[p for p in own if PurePosixPath(p).suffix.lower() in SRC]
  tests=[p for p in own if TEST.search(p)]
  cmake=[p for p in own if PurePosixPath(p).name=="CMakeLists.txt"]
  if src and not tests:out.append((system+"/tests/",system,"MEDIUM","Implementation exists without tracked local tests; central coverage may exist.","Real tests for actual contracts and applicable failure/concurrency behavior, linked to the owning target.",f"{len(src)} source files; no local test path."))
  if src and not cmake:out.append((system+"/CMakeLists.txt",system,"LOW","Sources exist without system-local CMake; parent-level ownership may be intentional.","Local target/source/dependency/test definition only if ownership belongs here.",f"{len(src)} source files; no local CMakeLists.txt."))
 return out
def scan(root):
 files=tracked(root); refs,warnings=refs_for(root,files); missing={}
 for target,origins in refs.items():
  absent=[(o,k) for o,k in sorted(origins) if not exists(target,o,set(files),root)]
  if absent:missing[target]=absent
 cand=l1_candidates(files)
 try:rev=subprocess.run(["git","rev-parse","HEAD"],cwd=root,check=True,text=True,stdout=subprocess.PIPE).stdout.strip()
 except Exception:rev="unavailable"
 lines=["# GPlatform — Level 1 Missing Files Inventory","",f"- Revision: {rev}",f"- Git-tracked files inventoried: {len(files)}",f"- Level 1 tracked files: {sum(p.startswith(L1+'/') for p in files)}",f"- Confirmed missing paths: {len(missing)}",f"- Level 1 candidates: {len(cand)}","","Level 1 receives the system-by-system architecture pass. All Git-tracked files across the repository are inventoried; supported text files are inspected for explicit file references.","CONFIRMED means an explicit reference exists and the target is absent. CANDIDATE means an architecture inference, not proof that a file is required.","","## 1. Level 1 — architecture-derived candidates"]
 if cand:
  for path,system,confidence,reason,expected,evidence in sorted(cand):
   lines+=["",f"### {path}","- Classification: CANDIDATE",f"- Owning system: {system}",f"- Confidence: {confidence}",f"- Rationale: {reason}",f"- Expected content: {expected}",f"- Evidence: {evidence}"]
 else:lines.append("- No candidates inferred by conservative rules.")
 lines+=["","## 2. Confirmed missing references — entire repository"]
 if missing:
  for target,origins in sorted(missing.items()):
   lines+=["",f"### {target}","- Classification: CONFIRMED","- Expected content: the resource required by the explicit reference."]
   lines += [f"- Referenced by {o} ({k})." for o,k in origins]
 else:lines.append("- No unresolved explicit file references detected.")
 lines+=["","## 3. Coverage notes","- git ls-files inventories every tracked file, including binary files.","- Binary and non-UTF-8 files are counted but not parsed as text; supported text files are checked for CMake, C/C++ include, and project-root path references.","- Generated, dynamic, macro-expanded, and external paths are not guessed to be missing.","- Candidate entries need ownership review; central tests or parent CMake ownership may make local files unnecessary.","- This is a missing-file report only, not a code-quality, build, or runtime report.",""]
 if warnings:
  print(f"READ WARNING: {len(warnings)} file(s) unreadable",file=sys.stderr)
  for w in warnings:print(w,file=sys.stderr)
 return "\n".join(lines)
def self_test():
 with tempfile.TemporaryDirectory() as t:
  root=Path(t);subprocess.run(["git","init","-q"],cwd=root,check=True)
  d=root/L1/"Demo"/"src";d.mkdir(parents=True)
  (d/"Demo.cpp").write_text('#include "AbsentContract.hpp"\n',encoding="utf-8")
  (root/"CMakeLists.txt").write_text(f'add_subdirectory("{L1}/Demo")\n',encoding="utf-8")
  (root/"opaque.bin").write_bytes(b"\0\x01");subprocess.run(["git","add","-A"],cwd=root,check=True)
  report=scan(root);assert "AbsentContract.hpp" in report;assert "Demo/tests/" in report;assert "Classification: CONFIRMED" in report
 print("SELF-TEST PASS: tracked inventory, missing include, Level 1 candidate and report classification")
def main():
 ap=argparse.ArgumentParser();ap.add_argument("--self-test",action="store_true");ap.add_argument("--output",default="level-1-missing-files-report.md");a=ap.parse_args()
 if a.self_test:self_test();return 0
 out=ROOT/a.output;tmp=out.with_suffix(out.suffix+".tmp");tmp.write_text(scan(ROOT),encoding="utf-8");tmp.replace(out);print(f"Report written: {out.name}");return 0
if __name__=="__main__":raise SystemExit(main())
