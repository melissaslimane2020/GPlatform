#!/usr/bin/env python3
"""GPlatform evidence-based missing-file and architecture inventory."""
import os, re, sys, datetime, subprocess
from pathlib import Path
from collections import defaultdict
ROOT=Path(__file__).resolve().parents[2]
SKIP={".git",".vs",".idea","build","out","dist","node_modules","__pycache__"}
META={"DOC","Docs","doc","docs","Tests","tests","Test","test","include","src","Public","public","cmake","CMake","benchmarks"}
def run():
    files=set(); dirs=set(); errors=[]
    for base,names,fnames in os.walk(ROOT):
        p=Path(base); names[:]=[n for n in names if n not in SKIP and not n.startswith(".git")]
        dirs.update((p/n).relative_to(ROOT).as_posix() for n in names)
        for n in fnames:
            try:
                f=p/n
                if f.is_file(): files.add(f.relative_to(ROOT).as_posix())
            except Exception as e: errors.append(str(e))
    refs=defaultdict(set)
    cm=re.compile(r"(?is)\b(add_subdirectory|include|configure_file|target_sources|add_library|add_executable)\s*\((.*?)\)")
    inc=re.compile(r'(?m)^\s*#\s*include\s*([<"])([^>"]+)[>"]')
    doc=re.compile(r'(?<![A-Za-z0-9_./-])((?:Levels|cmake|include|src|tests|test|apps|tools|platforms)/[A-Za-z0-9_./+@-]+\.[A-Za-z0-9_+-]+)')
    for name in sorted(files):
        p=ROOT/name
        if p.suffix.lower() not in {".c",".cc",".cpp",".cxx",".h",".hh",".hpp",".hxx",".cmake",".txt",".md",".rst"}: continue
        try: s=p.read_text(encoding="utf-8",errors="replace")
        except Exception as e: errors.append(f"{name}: {e}"); continue
        if p.name=="CMakeLists.txt" or p.suffix.lower()==".cmake":
            for m in cm.finditer(s):
                cmd=m.group(1).lower()
                vals=[a or b for a,b in re.findall(r'"([^"]+)"|([^\s()]+)',re.sub(r"(?m)#.*$","",m.group(2)))]
                if not vals: continue
                if cmd=="add_subdirectory": refs[vals[0].rstrip("/")+"/CMakeLists.txt"].add((name,cmd))
                elif cmd=="include" and vals[0].upper()!="OPTIONAL": refs[vals[0] if Path(vals[0]).suffix else vals[0]+".cmake"].add((name,cmd))
                elif cmd=="configure_file":
                    for v in vals[:2]: refs[v].add((name,cmd))
                else:
                    for v in vals:
                        if Path(v).suffix.lower() in {".cpp",".cc",".c",".h",".hpp"}: refs[v].add((name,cmd))
        if p.suffix.lower() in {".c",".cc",".cpp",".cxx",".h",".hh",".hpp",".hxx"}:
            for d,h in inc.findall(s):
                if d=='"' or h.startswith("GPlatform/"): refs[h].add((name,"include"))
        if p.suffix.lower() in {".md",".rst",".txt"}:
            for v in doc.findall(re.sub(r"~~~.*?~~~","",s,flags=re.S)): refs[v].add((name,"documentation"))
    missing={}
    for path,origins in refs.items():
        absent=[]
        for origin,why in origins:
            opts={path,(Path(origin).parent/path).as_posix()}
            if path.startswith("GPlatform/"): opts.update(x for x in files if x.endswith("/include/"+path))
            if not any(x in files or (ROOT/x).exists() for x in opts): absent.append((origin,why))
        if absent: missing[path]=absent
    levels=[]; systems=[]; inferred=[]
    lr=ROOT/"Levels"
    if lr.exists():
        for lev in sorted(x for x in lr.iterdir() if x.is_dir() and re.match(r"^Level_[0-9]+_",x.name)):
            child=sorted(x for x in lev.iterdir() if x.is_dir() and x.name not in META)
            own=[x for x in files if x.startswith(lev.relative_to(ROOT).as_posix()+"/")]
            levels.append((lev.name,len(own),len(child)))
            for d in child:
                base=d.relative_to(ROOT).as_posix(); fs=[x for x in own if x.startswith(base+"/")]
                impl=[x for x in fs if Path(x).suffix.lower() in {".c",".cc",".cpp",".cxx"}]
                heads=[x for x in fs if Path(x).suffix.lower() in {".h",".hh",".hpp",".hxx"}]
                tests=[x for x in fs if re.search(r"(^|/)(tests?|Tests?)(/|$)",x)]
                docs=[x for x in fs if Path(x).suffix.lower() in {".md",".rst"}]
                cmakes=[x for x in fs if Path(x).name=="CMakeLists.txt"]
                systems.append((lev.name,base,len(fs),len(impl),len(heads),len(tests),len(docs),len(cmakes)))
                ev=f"implementation={len(impl)}, headers={len(heads)}, tests={len(tests)}"
                if impl and not heads: inferred.append((base+"/include/<public-contract>.hpp",lev.name,base,"medium","Implementation exists without a local header; API may be owned elsewhere.","If public: API types, ownership/lifetime/concurrency/error contracts.",ev))
                if impl and not tests: inferred.append((base+"/tests/<suite>/",lev.name,base,"medium","Implementation exists without local tests; centralized coverage may exist.","Real tests linked to the owner target, classified by responsibility.",ev))
                if impl and not docs: inferred.append((base+"/ARCHITECTURE.md",lev.name,base,"medium","Implementation exists without local architecture documentation.","Ownership, responsibilities, contracts, dependencies, lifecycle, failure, integration and tests.",ev))
                if (impl or heads) and not cmakes: inferred.append((base+"/CMakeLists.txt",lev.name,base,"low","Source exists without local CMake; parent ownership may be intentional.","Targets, sources, dependencies and tests, or explicit documentation of parent ownership.",ev))
    try: rev=subprocess.check_output(["git","rev-parse","HEAD"],cwd=ROOT,text=True,timeout=10).strip()
    except Exception as e: rev="unavailable"; errors.append(str(e))
    out=["# GPlatform Missing Files and Architecture Inventory","",f"- Revision: {rev}",f"- Files: {len(files)}",f"- Directories: {len(dirs)}",f"- Levels: {len(levels)}",f"- System folders: {len(systems)}",f"- Explicit references: {len(refs)}",f"- Confirmed missing: {len(missing)}",f"- Inferred candidates: {len(inferred)}",f"- Scan errors: {len(errors)}","","## Level coverage"]
    out += [f"- {n}: files={f}; system folders={s}" for n,f,s in levels]
    out += ["","## Confirmed missing files"]
    for path,origins in sorted(missing.items()):
        out += ["",f"### {path}","- Classification: CONFIRMED","- Expected content: "+("CMake target/source/dependency/test definition" if path.endswith("CMakeLists.txt") else "the resource, API, implementation or document required by its reference")]
        out += [f"- Referenced by {o} ({w})" for o,w in sorted(origins)]
    out += ["","## Inferred architecture candidates"]
    for path,lev,system,confidence,why,expected,evidence in sorted(inferred):
        out += ["",f"### {path}",f"- Level/system: {lev} / {system}",f"- Confidence: {confidence}",f"- Rationale: {why}",f"- Expected content: {expected}",f"- Evidence: {evidence}"]
    out += ["","## System inventory"]
    out += [f"- {p}: files={f}, implementation={i}, headers={h}, tests={t}, docs={d}, local-CMake={c}" for lev,p,f,i,h,t,d,c in systems]
    out += ["","## Errors"]+([f"- {e}" for e in errors] if errors else ["None"])
    out += ["","## Limits","- The complete repository tree and all Level folders are inventoried; known build/VCS output folders are excluded from content scanning.","- Explicit CMake references, C/C++ includes and documentation paths are checked.","- Inferred candidates are not confirmed missing files; responsibility may intentionally live elsewhere.","- Static analysis cannot prove files with no trace in source, contracts or specifications. Complete discovery requires owner-approved specifications and human review.","- Existing files, including empty or incomplete files, are not missing files. This report does not assess code quality or build success.","- Read failures are recorded and do not stop the scan."]
    md="\n".join(out)
    for n,data in [("missing-files-report.md",md),("missing-files-report.txt",re.sub(r"[#*]","",md))]:
        tmp=ROOT/(n+".tmp")
        try: tmp.write_text(data,encoding="utf-8"); tmp.replace(ROOT/n)
        except Exception as e: errors.append(f"report write {n}: {e}")
    print(f"files={len(files)} levels={len(levels)} systems={len(systems)} confirmed={len(missing)} inferred={len(inferred)} errors={len(errors)}")
    return 0
def self_test():
    import tempfile
    global ROOT
    previous=ROOT
    try:
        with tempfile.TemporaryDirectory() as temp:
            ROOT=Path(temp)
            source=ROOT/"Levels/Level_1_Foundation/Sample/src"
            source.mkdir(parents=True)
            (source/"Sample.cpp").write_text('#include "MissingContract.hpp"\\n',encoding="utf-8")
            (ROOT/"CMakeLists.txt").write_text('add_subdirectory("Levels/Level_1_Foundation/Sample")\\n',encoding="utf-8")
            run()
            md=(ROOT/"missing-files-report.md").read_text(encoding="utf-8")
            assert "MissingContract.hpp" in md, "explicit missing include was not reported"
            assert "Sample/ARCHITECTURE.md" in md, "inferred documentation gap was not reported"
            assert "Level_1_Foundation" in md, "Level discovery failed"
        print("SELF-TEST PASS: reference detection, Level/system discovery, inference and report generation")
    finally:
        ROOT=previous

if __name__=="__main__":
    raise SystemExit(self_test() if "--self-test" in sys.argv else run())
