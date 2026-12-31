#!/usr/bin/env python3
"""Manual-only, four-request OpenAI repair loop for Windows/MSVC GPlatform builds."""
import json, os, re, shutil, subprocess, sys, urllib.error, urllib.request
from pathlib import Path, PurePosixPath

ROOT = Path(os.environ.get("GITHUB_WORKSPACE", Path.cwd())).resolve()
TEMP = Path(os.environ.get("RUNNER_TEMP", str(ROOT / "_temp")))
DIAG, BUILD, VCPKG = TEMP / "gplatform-ai-repair", TEMP / "GPlatform-build" / "windows-msvc-ai", TEMP / "gplatform-vcpkg-ai"
DIAG.mkdir(parents=True, exist_ok=True)
MAX_CALLS, MODEL = 4, os.environ.get("OPENAI_MODEL", "gpt-6.2-sol")
CONFIG = os.environ.get("BUILD_CONFIGURATION", "Release")
WARNINGS = "ON" if os.environ.get("WARNINGS_AS_ERRORS", "false").lower() == "true" else "OFF"

def log(s): print(s, flush=True)

def run(args, filename, cwd=ROOT):
    path = DIAG / filename
    log("$ " + " ".join(map(str, args)))
    with path.open("w", encoding="utf-8", errors="replace") as out:
        try:
            p = subprocess.Popen(list(map(str, args)), cwd=str(cwd), stdout=subprocess.PIPE,
                                 stderr=subprocess.STDOUT, text=True, errors="replace", shell=False)
            for line in p.stdout:
                out.write(line); out.flush(); print(line, end="", flush=True)
            return p.wait()
        except Exception as e:
            out.write(f"{type(e).__name__}: {e}\n"); log(f"Command failed: {e}"); return 127

def git(*args, name): return run(["git", *args], name)

def report(status, reason, calls, commits, stages):
    data = {"status": status, "reason": reason, "branch": "main", "model": MODEL,
            "api_requests_used": calls, "api_request_limit": MAX_CALLS,
            "published_commits": commits, "stages": stages,
            "hardware_dependent_tests": "NOT_RUN unless supported and registered by CTest"}
    (DIAG / "final-report.json").write_text(json.dumps(data, indent=2), encoding="utf-8")
    (DIAG / "final-report.txt").write_text(
        f"Status: {status}\nReason: {reason}\nAPI requests: {calls}/{MAX_CALLS}\n"
        f"Published commits: {', '.join(commits) if commits else 'none'}\n", encoding="utf-8")

def setup_vcpkg():
    """Prepare the pinned toolchain; report every failure to the repair loop."""
    summary = DIAG / "vcpkg-setup-summary.txt"
    def failed(message):
        summary.write_text(message + "\\n", encoding="utf-8")
        return None, message
    try:
        baseline = json.loads((ROOT / "vcpkg-configuration.json").read_text(encoding="utf-8-sig"))["default-registry"]["baseline"]
    except Exception as e:
        return failed(f"Cannot read pinned vcpkg baseline: {type(e).__name__}: {e}")
    if not isinstance(baseline, str) or not re.fullmatch(r"[0-9a-fA-F]{40}", baseline):
        return failed("Pinned vcpkg baseline is not a 40-character SHA-1 commit.")
    if VCPKG.exists():
        try: shutil.rmtree(VCPKG)
        except Exception as e: return failed(f"Cannot clear previous vcpkg directory: {type(e).__name__}: {e}")
    try: VCPKG.mkdir(parents=True)
    except Exception as e: return failed(f"Cannot create vcpkg directory: {type(e).__name__}: {e}")
    cmds = [
        (["git", "init", "--object-format=sha1", VCPKG], "vcpkg-init.log"),
        (["git", "-C", VCPKG, "remote", "add", "origin", "https://github.com/microsoft/vcpkg"], "vcpkg-remote.log"),
        (["git", "-C", VCPKG, "fetch", "--depth", "1", "origin", baseline], "vcpkg-fetch.log"),
        (["git", "-C", VCPKG, "checkout", "--detach", "FETCH_HEAD"], "vcpkg-checkout.log"),
    ]
    for args, name in cmds:
        if run(args, name) != 0: return failed(f"Pinned vcpkg setup failed at {name}.")
    actual = subprocess.run(["git", "-C", str(VCPKG), "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    if actual.lower() != baseline.lower(): return failed("Pinned vcpkg commit verification failed.")
    bootstrap = VCPKG / "bootstrap-vcpkg.bat"
    if not bootstrap.is_file(): return failed("vcpkg bootstrap-vcpkg.bat is missing after checkout.")
    if run(["cmd.exe", "/d", "/c", "call", "bootstrap-vcpkg.bat", "-disableMetrics"], "vcpkg-bootstrap.log", cwd=VCPKG) != 0:
        return failed("vcpkg bootstrap failed; inspect vcpkg-bootstrap.log.")
    toolchain = VCPKG / "scripts" / "buildsystems" / "vcpkg.cmake"
    if not (VCPKG / "vcpkg.exe").is_file() or not toolchain.is_file(): return failed("vcpkg bootstrap outputs are incomplete.")
    os.environ["VCPKG_ROOT"], os.environ["VCPKG_DEFAULT_TRIPLET"] = str(VCPKG), "x64-windows-static"
    summary.write_text(f"vcpkg setup succeeded at pinned baseline {baseline}.\\n", encoding="utf-8")
    return str(toolchain), None

def build_test(round_no, toolchain):
    BUILD.mkdir(parents=True, exist_ok=True)
    configure = ["cmake", "-S", ROOT, "-B", BUILD, "-G", "Visual Studio 17 2022", "-A", "x64",
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", "-DVCPKG_TARGET_TRIPLET=x64-windows-static",
        "-DGPLATFORM_BUILD_TESTS=ON", f"-DGPLATFORM_ENABLE_WARNINGS_AS_ERRORS={WARNINGS}",
        "-DCMAKE_VERBOSE_MAKEFILE=ON"]
    if run(configure, f"round-{round_no}-configure.log") != 0:
        return False, "CMake configure", f"round-{round_no}-configure.log"
    if run(["cmake", "--build", BUILD, "--config", CONFIG, "--parallel", "--verbose"], f"round-{round_no}-build.log") != 0:
        return False, "MSVC build", f"round-{round_no}-build.log"
    executables = list(BUILD.rglob("GPlatform.exe"))
    if len(executables) != 1:
        (DIAG / f"round-{round_no}-executable-check.txt").write_text(
            f"Expected exactly one GPlatform.exe below {BUILD}; found {len(executables)}\n" +
            "\n".join(str(p) for p in executables), encoding="utf-8")
        return False, "GPlatform executable verification", f"round-{round_no}-executable-check.txt"
    if run(["ctest", "--test-dir", BUILD, "-C", CONFIG, "--output-on-failure", "--parallel", "2"], f"round-{round_no}-ctest.log") != 0:
        return False, "CTest", f"round-{round_no}-ctest.log"
    ctest_text = (DIAG / f"round-{round_no}-ctest.log").read_text(encoding="utf-8", errors="replace")
    summary = re.search(r"100% tests passed, 0 tests failed out of (\d+)", ctest_text)
    if not summary or int(summary.group(1)) < 1:
        return False, "CTest verification (no confirmed passing test suite)", f"round-{round_no}-ctest.log"
    return True, "CMake configure, MSVC build, GPlatform.exe verification, and CTest", f"round-{round_no}-ctest.log"

def context(logfile):
    p = DIAG / logfile
    try: text = p.read_text(encoding="utf-8", errors="replace")[-60000:]
    except OSError: text = "Could not read diagnostic log."
    excerpts, seen = [], set()
    pattern = re.compile(r'(?P<file>(?:[A-Za-z]:)?[^\r\n\"<>|]+?\.(?:cpp|cc|cxx|h|hpp|inl))\((?P<line>\d+)(?:,\d+)?\)', re.I)
    for m in pattern.finditer(text):
        candidate = Path(m.group("file").strip().strip('"'))
        if not candidate.is_absolute(): candidate = ROOT / candidate
        try:
            candidate = candidate.resolve(); rel = candidate.relative_to(ROOT)
            if rel.as_posix() in seen or ".github" in rel.parts or not candidate.is_file(): continue
            seen.add(rel.as_posix()); lines = candidate.read_text(encoding="utf-8", errors="replace").splitlines()
            excerpts.append(f"\n--- SOURCE {rel.as_posix()} ---\n" + "\n".join(f"{i+1}: {v}" for i,v in enumerate(lines[:350]))[:7000])
            if len(excerpts) == 8: break
        except Exception: continue
    return f"\n--- FAILURE LOG: {logfile} ---\n{text}" + "\n".join(excerpts)

def ask_model(call_no, stage, logfile):
    key_name = f"OPENAI_API_KEY_{call_no}"
    key = os.environ.get(key_name, "").strip()
    if not key: raise RuntimeError(f"GitHub secret {key_name} is missing or empty; no request was sent.")
    system = ("You are a senior C++/CMake/MSVC engineer repairing GPlatform. Diagnose the concrete failure. "
      "Return ONLY a unified git diff from repository root, with no Markdown fences, explanations, commands, scripts, "
      "or workflow edits. Make the smallest evidence-based real fix. Partial fixes are acceptable. Never remove tests, "
      "weaken assertions, invent APIs, or modify .github, automation scripts, secrets, generated output, or third-party code. "
      "If no safe evidence-based patch is possible, return exactly NO_SAFE_PATCH.")
    user = (f"Repository: melissaslimane2020/GPlatform\nBranch: main\nConfiguration: {CONFIG}\nFailure stage: {stage}\n"
      f"Request {call_no}/{MAX_CALLS}. CMake configure, MSVC build, and CTest are run in order; CTest runs only after build succeeds. "
      "Fix the actual failure below. The patch is path-validated and pushed to main only if valid.\n" + context(logfile))
    body = json.dumps({"model": MODEL, "input": [
        {"role": "system", "content": [{"type": "input_text", "text": system}]},
        {"role": "user", "content": [{"type": "input_text", "text": user}]}
      ], "max_output_tokens": 14000}).encode()
    req = urllib.request.Request("https://api.openai.com/v1/responses", data=body,
        headers={"Authorization": "Bearer " + key, "Content-Type": "application/json"}, method="POST")
    # One HTTP attempt only. Timeouts and errors consume this numbered request; no retry/fallback.
    try:
        with urllib.request.urlopen(req, timeout=180) as response: data = json.loads(response.read())
    except urllib.error.HTTPError as e:
        raise RuntimeError(f"OpenAI HTTP {e.code}: {e.read().decode(errors='replace')[:3000]}") from e
    except Exception as e: raise RuntimeError(f"OpenAI request failed (attempt counted): {type(e).__name__}: {e}") from e
    (DIAG / f"api-response-{call_no}-metadata.json").write_text(json.dumps({k:v for k,v in data.items() if k != "output"}, indent=2), encoding="utf-8")
    answer = data.get("output_text")
    if not isinstance(answer, str):
        answer = "\n".join(c.get("text", "") for item in data.get("output", []) if item.get("type") == "message"
          for c in item.get("content", []) if c.get("type") == "output_text")
    if not answer.strip(): raise RuntimeError("OpenAI response contained no output text.")
    return answer.strip()

def patch_text(answer):
    value = answer.strip()
    if value == "NO_SAFE_PATCH": return value
    if value.startswith(chr(96)*3 + "diff") and value.endswith(chr(96)*3): value = value[7:-3].strip()
    elif value.startswith(chr(96)*3) and value.endswith(chr(96)*3): value = value[3:-3].strip()
    if not value.startswith("diff --git "): raise RuntimeError("Model did not return a unified git diff.")
    if len(value.encode()) > 500000: raise RuntimeError("Patch exceeds 500 KB.")
    return value + "\n"

def publish_patch(patch, call_no, commits):
    paths = re.findall(r"^\+\+\+ b/(.+)$", patch, re.M)
    if not paths: raise RuntimeError("Patch has no target paths (deletions are not accepted).")
    if re.search(r"^(?:new file mode|old mode|new mode) (?:120000|160000)$", patch, re.M):
        raise RuntimeError("Symlink and submodule mode changes are forbidden.")
    for raw in paths:
        p = PurePosixPath(raw); low = raw.lower()
        if raw == ".gitmodules": raise RuntimeError("Submodule configuration changes are forbidden.")
        if p.is_absolute() or ".." in p.parts or not p.parts: raise RuntimeError(f"Unsafe path: {raw}")
        if p.parts[0] in (".git", ".github"): raise RuntimeError(f"Protected automation path: {raw}")
        if any(x.lower() in ("secrets", "credentials", "keys", "private") for x in p.parts) or re.search(r"secret|credential|private.?key|\.(pem|p12|pfx|key)$", low):
            raise RuntimeError(f"Sensitive path forbidden: {raw}")
    pf = DIAG / f"repair-{call_no}.patch"; pf.write_text(patch, encoding="utf-8")
    if git("apply", "--check", str(pf), name=f"patch-{call_no}-check.log") != 0: raise RuntimeError("git apply --check rejected patch.")
    if git("apply", str(pf), name=f"patch-{call_no}-apply.log") != 0: raise RuntimeError("git apply failed.")
    if git("diff", "--check", name=f"patch-{call_no}-diff-check.log") != 0:
        git("reset", "--hard", "HEAD", name=f"patch-{call_no}-revert.log"); raise RuntimeError("git diff --check failed; patch reverted.")
    changes = subprocess.run(["git", "diff", "--name-status"], cwd=ROOT, capture_output=True, text=True).stdout.splitlines()
    if not changes: raise RuntimeError("Patch produced no changes.")
    for line in changes:
        state, _, path = line.partition("\t")
        if state.startswith(("D", "R", "C")) or path.startswith((".github/", ".git/")):
            git("reset", "--hard", "HEAD", name=f"patch-{call_no}-revert.log"); raise RuntimeError(f"Forbidden change: {line}")
    if git("add", "-A", name=f"patch-{call_no}-stage.log") != 0: raise RuntimeError("git add failed.")
    if git("diff", "--cached", "--check", name=f"patch-{call_no}-staged-check.log") != 0: raise RuntimeError("Staged diff check failed.")
    if git("commit", "-m", f"Fix Windows build/test failure (AI repair {call_no}/4)", name=f"patch-{call_no}-commit.log") != 0:
        raise RuntimeError("Commit failed; patch was not published.")
    if git("push", "origin", "HEAD:refs/heads/main", name=f"patch-{call_no}-push.log") != 0:
        raise RuntimeError("Direct push to main rejected; no force push or alternate branch attempted.")
    sha = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()
    commits.append(sha)
    if git("fetch", "origin", "main", name=f"patch-{call_no}-verify-fetch.log") != 0: raise RuntimeError("Push occurred, but verification fetch failed.")
    remote = subprocess.run(["git", "rev-parse", "origin/main"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()
    if remote != sha: raise RuntimeError(f"Published commit {sha} is not current origin/main {remote}; stopping.")
    if git("reset", "--hard", "origin/main", name=f"patch-{call_no}-verify-reset.log") != 0: raise RuntimeError("Could not reset to verified main.")
    log("Published and verified main commit: " + sha)

def main():
    calls, commits, stages = 0, [], []
    status, reason = "INCOMPLETE", "No verified terminal result."
    try:
        if os.environ.get("GITHUB_REF", "refs/heads/main") != "refs/heads/main": raise RuntimeError("Only refs/heads/main is permitted.")
        fmt = subprocess.run(["git", "rev-parse", "--show-object-format"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()
        if fmt != "sha1": raise RuntimeError(f"Expected SHA-1 Git object format, got {fmt}.")
        if git("fetch", "origin", "main", name="initial-fetch-main.log") != 0 or git("checkout", "--detach", "origin/main", name="initial-checkout-main.log") != 0:
            raise RuntimeError("Could not checkout latest origin/main in detached mode.")
        log("Starting from main " + subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip())
        for round_no in range(1, MAX_CALLS + 2):
            if round_no > 1:
                if git("fetch", "origin", "main", name=f"round-{round_no}-fetch-main.log") != 0 or git("reset", "--hard", "origin/main", name=f"round-{round_no}-reset-main.log") != 0:
                    raise RuntimeError("Could not synchronize latest main before automatic retry.")
            toolchain, setup_error = setup_vcpkg()
            if setup_error:
                passed, stage, logfile = False, "vcpkg environment setup", "vcpkg-setup-summary.txt"
            else:
                passed, stage, logfile = build_test(round_no, toolchain)
            stages.append({"round": round_no, "stage": stage, "success": passed, "log": logfile})
            if passed:
                status, reason = "SUCCESS", "vcpkg setup, CMake configure, full MSVC build, GPlatform.exe verification, and CTest passed on current main."
                break
            if calls == MAX_CALLS:
                status, reason = "INCOMPLETE", "Four API requests were used; the latest main still has a failing stage."
                break
            next_key = f"OPENAI_API_KEY_{calls + 1}"
            if not os.environ.get(next_key, "").strip():
                status, reason = "INCOMPLETE", f"GitHub secret {next_key} is missing or empty; no API request was sent."
                break
            calls += 1
            log(f"OpenAI repair request {calls}/{MAX_CALLS} via OPENAI_API_KEY_{calls}; stage={stage}")
            answer = ask_model(calls, stage, logfile)
            patch = patch_text(answer)
            if patch == "NO_SAFE_PATCH":
                status, reason = "INCOMPLETE", f"Model found no safe evidence-based patch for {stage}."
                break
            publish_patch(patch, calls, commits)
            stages.append({"round": round_no, "stage": "AI patch validated and published to main", "success": True, "api_request": calls, "commit": commits[-1]})
            log("Automatically starting the next complete build/test round in this same manually initiated workflow run.")
        else:
            status, reason = "INCOMPLETE", "Repair loop ended without verified build/test success."
    except Exception as e:
        status, reason = "INCOMPLETE", f"{type(e).__name__}: {e}"
    finally:
        report(status, reason, calls, commits, stages)
        log(f"FINAL STATUS: {status} — {reason}")
    return 0 if status == "SUCCESS" else 1

if __name__ == "__main__": sys.exit(main())
