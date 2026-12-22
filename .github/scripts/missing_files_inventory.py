#!/usr/bin/env python3
"""Repository-wide inventory of absent paths explicitly required by source references."""
import os,re,sys,datetime,subprocess
from pathlib import Path
from collections import defaultdict
R=Path(__file__).resolve().parents[1]
SKIP={".git",".vs",".idea","build","out","dist","node_modules","__pycache__","third_party","ThirdParty"}
EXT={".c",".cc",".cpp",".cxx",".h",".hh",".hpp",".hxx",".ixx",".cppm",".cmake",".txt",".json",".yml",".yaml"}
CM=re.compile(r"(?is)\b(add_subdirectory|include|configure_file|target_sources|add_library|add_executable)\s*\((.*?)\)")
INC=re.compile(r'(?m)^\s*#\s*include\s*([<"])([^>"]+)[>"]')
PATH=re.compile(r'(?<![A-Za-z0-9_./-])((?:Levels|cmake|include|src|tests|test|apps|tools|platforms)/[A-Za-z0-9_./+@-]+\.[A-Za-z0-9_+-]+)')
def rel(p):
 try:return p.resolve().relative_to(R).as_posix()
 except:return str(p)
def main():
 known=set();refs=defaultdict(set);errors=[]
 for base,ds,fs in os.walk(R):
  ds[:]=[d for d in ds if d not in SKIP and not d.startswith(".git")]
  for n in fs:
   p=Path(base)/n
   if p.is_file():known.add(rel(p))
 for p in sorted(R.rglob("*")):
  if not p.is_file() or any(x in SKIP for x in p.relative_to(R).parts) or p.suffix.lower() not in EXT:continue
  o=rel(p)
  try:
   s=p.read_text(encoding="utf-8",errors="replace")
   if p.name=="CMakeLists.txt" or p.suffix==".cmake":
    for m in CM.finditer(s):
     c,b=m.group(1).lower(),re.sub(r"(?m)#.*$","",m.group(2))
     v=[a or z for a,z in re.findall(r'"([^"]+)"|([^\s()]+)',b)]
     if c=="add_subdirectory" and v:refs[v[0].rstrip("/")+"/CMakeLists.txt"].add((o,"CMake add_subdirectory"))
     elif c=="include" and v and not v[0].startswith(("OPTIONAL","RESULT_VARIABLE","NO_POLICY_SCOPE")):refs[v[0] if Path(v[0]).suffix else v[0]+".cmake"].add((o,"CMake include"))
     elif c=="configure_file":
      for x in v[:2]:refs[x].add((o,"CMake configure_file"))
     elif c in ("target_sources","add_library","add_executable"):
      for x in v:
       if Path(x).suffix.lower() in EXT and not x.startswith(("$","-")):refs[x].add((o,"CMake target source"))
   if p.suffix.lower() in {".cpp",".cc",".c",".cxx",".h",".hpp",".hh",".hxx",".ixx",".cppm"}:
    for op,h in INC.findall(s):
     if op=='"' or h.startswith("GPlatform/"):
      opts=[h,(Path(o).parent/h).as_posix(),(Path(o).parent/"include"/h).as_posix()]
      opts += [x for x in known if h.startswith("GPlatform/") and x.endswith("/include/"+h)]
      if not any(x in known or (R/x).exists() for x in opts):refs[h].add((o,"C/C++ include"))
   if p.suffix.lower() in {".md",".rst",".txt"}:
    f=chr(96)*3;s=re.sub(f+r".*?"+f,"",s,flags=re.S)
    for h in PATH.findall(s):refs[h].add((o,"documentation path"))
  except Exception as e:errors.append(f"{o}: {type(e).__name__}: {e}")
 missing={}
 for h,orig in refs.items():
  absent=[]
  for o,w in orig:
   opts=[h,(Path(o).parent/h).as_posix(),(Path(o).parent/"include"/h).as_posix()]
   if h.startswith("GPlatform/"):opts += [x for x in known if x.endswith("/include/"+h)]
   if not any(x in known or (R/x).exists() for x in opts):absent.append((o,w))
  if absent:missing[h]=absent
 try:commit=subprocess.check_output(["git","rev-parse","HEAD"],cwd=R,text=True,timeout=10).strip()
 except Exception as e:commit="unknown";errors.append("git revision: "+str(e))
 def content(h):
  e=Path(h).suffix.lower()
  if Path(h).name=="CMakeLists.txt" or e==".cmake":return "تعريف الأهداف ومصادرها وتبعياتها وإعدادات المنصة والاختبارات."
  if e in {".hpp",".h",".hh",".hxx"}:return "الواجهة العامة والأنواع والعقود والتواقيع وقواعد الملكية والعمر والتزامن والأخطاء."
  if e in {".cpp",".cc",".c",".cxx"}:return "التنفيذ الفعلي للوظائف وربطها بالمكونات المالكة ومعالجة النجاح والفشل؛ لا Stub أو ملف فارغ."
  if e in {".json",".yml",".yaml"}:return "بيانات وإعدادات مطابقة للمخطط الذي يستهلكه المرجع."
  if e in {".md",".rst",".txt"}:return "الغرض والملكية والعقود والتبعيات وطريقة الاستخدام والاختبارات."
  return "المورد المحدد الذي يتوقعه المرجع وبالصيغة والبنية المطلوبة."
 out=["# GPlatform — تقرير الملفات الناقصة","",f"- وقت الفحص: {datetime.datetime.now(datetime.timezone.utc).isoformat()}",f"- Commit: {commit}",f"- الملفات المفهرسة: {len(known)}",f"- المراجع المحللة: {len(refs)}",f"- الملفات الناقصة: {len(missing)}",f"- تعذرات الفحص: {len(errors)}","","> الملفات الغائبة فقط؛ لا يسجل أخطاء البناء أو عيوب الملفات الموجودة. كل نتيجة مرتبطة بمرجع صريح.","","## الملفات الناقصة",""]
 for h,orig in sorted(missing.items()):
  out += [f"- **{h}**","  - المحتوى المتوقع: "+content(h),"  - المرجع: "+", ".join(sorted({o for o,w in orig})),"  - سبب الطلب: "+", ".join(sorted({w for o,w in orig})),""]
 if not missing:out += ["لم يعثر الفحص على ملفات غائبة ضمن المراجع الصريحة التي أمكن تحليلها.",""]
 if errors:out += ["## تغطية الفحص","تعذر تحليل بعض الملفات؛ استمر الفحص لبقية المستودع. هذه ليست عناصر نقص."]+["- "+e for e in errors]+[""]
 out += ["## حدود الاستنتاج","يفحص كامل شجرة المستودع ومراجع CMake وتضمينات C/C++ ومسارات التوثيق الصريحة. لا يمكن إثبات ملف غير مذكور في أي عقد أو مرجع قابل للتحليل. الملفات الموجودة ذات التنفيذ الناقص مستبعدة.",""]
 md="\n".join(out);txt=re.sub(r"[#*]","",md)
 for n,d in [("missing-files-report.md",md),("missing-files-report.txt",txt)]:
  t=R/(n+".tmp")
  try:t.write_text(d,encoding="utf-8");t.replace(R/n)
  except Exception as e:errors.append(f"report {n}: {e}")
 print(f"Files={len(known)} Missing={len(missing)} ScanExceptions={len(errors)}")
 return 0
if __name__=="__main__":sys.exit(main())
