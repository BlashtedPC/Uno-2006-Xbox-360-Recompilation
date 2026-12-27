"""Preflight and diagnostic helpers for the existing UNO Linux setup."""
import os
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

def clean_launcher_env(env=None):
    """Do not let AppImage's private libraries replace native game/tool libraries."""
    env=dict(os.environ if env is None else env)
    appdir=env.get("APPDIR")
    if appdir and os.path.isabs(appdir) and appdir != "/":
        root=os.path.realpath(appdir)
        def outside(path):
            if not path: return False  # empty loader entry means CWD
            try: return os.path.commonpath((root,os.path.realpath(path))) != root
            except ValueError: return True
        for key in ("LD_LIBRARY_PATH","LIBRARY_PATH","CPATH","CPLUS_INCLUDE_PATH","C_INCLUDE_PATH","PKG_CONFIG_PATH"):
            if key in env:
                keep=[p for p in env[key].split(os.pathsep) if outside(p)]
                if keep: env[key]=os.pathsep.join(keep)
                else: env.pop(key,None)
        for key in ("LD_PRELOAD","LD_AUDIT"):
            if key in env:
                keep=[p for p in re.split(r"[:\s]+",env[key]) if outside(p)]
                if keep: env[key]=":".join(keep)
                else: env.pop(key,None)
    return env

def runtime_loader_check(paths, library_dir=None, *, runner=subprocess.run):
    """Ask the actual host ELF loader to resolve the known bundled runtime.
    The loader's --list mode doesn't execute the game or constructors.
    """
    loader=next((Path(p) for p in ("/lib64/ld-linux-x86-64.so.2",
                  "/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2") if Path(p).is_file()),None)
    if loader is None:
        raise RuntimeError("UNO requires a native x86-64 glibc Linux system (ELF loader not found).")
    env=clean_launcher_env()
    if library_dir is not None:
        env["LD_LIBRARY_PATH"]=str(library_dir)+(os.pathsep+env["LD_LIBRARY_PATH"] if env.get("LD_LIBRARY_PATH") else "")
    for path in paths:
        result=runner([str(loader),"--list",str(Path(path).resolve())],capture_output=True,
                      text=True,errors="replace",timeout=30,env=env)
        output=(result.stdout or "")+"\n"+(result.stderr or "")
        if result.returncode or re.search(r"\bnot found\b|no version information available|cannot open shared object",output,re.I):
            bad=[x.strip() for x in output.splitlines() if "not found" in x.lower() or "error" in x.lower() or "no version information available" in x.lower() or "cannot open shared object" in x.lower()]
            if not bad: bad=[x.strip() for x in output.splitlines() if x.strip()][-4:]
            raise RuntimeError(f"Linux runtime dependency check failed for {Path(path).name}: "
                               + "; ".join(bad[:6]) +
                               ". Use a supported updated Linux/SteamOS installation; do not copy arbitrary system libraries.")

def runtime_symbols_check(manifest):
    """Resolve every required C++/ABI symbol in a disposable native process.
    Never call the symbols or load the original title.
    """
    root=Path(manifest).resolve().parent.parent
    abi=json.loads(Path(manifest).read_text(encoding="utf-8"))
    rows=abi.get("host_objects",[])
    files=sorted((root/"port/host-objects").rglob("*.o"))
    if len(files)!=abi.get("objects") or len(rows)!=len(files):
        raise RuntimeError("UNO host-object inventory is incomplete. Extract a fresh Linux ZIP before retrying.")
    expected={f.relative_to(root).as_posix(): f for f in files}
    if set(expected)!={row.get("path") for row in rows}:
        raise RuntimeError("UNO host-object inventory does not match the bundle. Extract a fresh Linux ZIP.")
    for row in rows:
        with expected[row["path"]].open("rb") as f:
            actual=hashlib.file_digest(f,"sha256").hexdigest()
        if actual!=row.get("sha256"):
            raise RuntimeError(f"UNO host object is damaged or from another build: {row['path']}. Extract the current ZIP again.")
    probe = r'''import ctypes,json,re,sys
m=json.load(open(sys.argv[1],encoding="utf-8"))
rows=m.get("symbols",[])
if m.get("schema")!=1 or not rows or len(rows)>2000:
    sys.exit("Invalid UNO Linux host ABI manifest")
libs=[ctypes.CDLL(x) for x in ("libstdc++.so.6","libc.so.6","libgcc_s.so.1")]
missing=[]
for row in rows:
    n=row.get("name","")
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*",n): sys.exit("Invalid UNO Linux ABI symbol")
    if not any(hasattr(lib,n) for lib in libs): missing.append(n)
if missing: sys.exit("Missing host C++ runtime symbols: "+", ".join(missing[:8])+
                      (" (and more)" if len(missing)>8 else ""))
print(f"UNO C++ runtime compatibility passed ({len(rows)} required symbols).")
'''
    result=subprocess.run([sys.executable,"-I","-c",probe,str(manifest)],capture_output=True,
                          text=True,errors="replace",timeout=30,env=clean_launcher_env())
    if result.returncode:
        raise RuntimeError("Linux host C++ runtime compatibility failed: "+
                           (result.stderr or result.stdout).strip()[-1500:]+
                           ". Update the supported system C++ runtime, then retry.")
    print(result.stdout.strip(),flush=True)

class SetupStepError(RuntimeError):
    def __init__(self,message,code,memory_pressure=False,interrupted=False):
        super().__init__(message)
        self.code=code
        self.memory_pressure=memory_pressure
        self.interrupted=interrupted

# Match an explicit compiler/linker memory diagnostic, not an arbitrary
# source line containing "memory" or a general Ninja exit code.
_EXPLICIT_MEMORY=re.compile(
    r"LLVM ERROR: out of memory|fatal error:.*(?:out of memory|cannot allocate memory)|"
    r"(?:clang(?:\+\+)?|ld(?:\.lld)?|collect2|cc1plus):.*(?:out of memory|cannot allocate memory)|"
    r"virtual memory exhausted|std::bad_alloc",re.I)

def oom_kills(proc=Path('/proc'), cgroup=Path('/sys/fs/cgroup')):
    try:
        rel=next(line[4:] for line in (proc/'self/cgroup').read_text().splitlines() if line.startswith('0::/'))
        if rel.startswith('/') or '..' in Path(rel).parts:return None
        root=cgroup.resolve();node=(root/rel).resolve()
        if node!=root and root not in node.parents:return None
        for name in ('memory.events.local','memory.events'):
            try:
                d=dict(line.split() for line in (node/name).read_text().splitlines())
                if 'oom_kill' in d:return int(d['oom_kill'])
            except (OSError,ValueError):pass
    except (OSError,ValueError,StopIteration):pass
    return None

def run_logged(args, *, phase, log, env=None, cwd=None):
    """Stream specific setup failure details and retain a durable per-attempt log."""
    args=[str(x) for x in args]
    log=Path(log); log.parent.mkdir(parents=True,exist_ok=True)
    errors=[]; tail=[]; memory_pressure=False; interrupted=False
    with log.open("a",encoding="utf-8") as out:
        out.write(f"\n--- {phase} ---\n")
        out.write(repr(args)+"\n"); out.flush()
        try:
            with subprocess.Popen(args,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,
                                  text=True,encoding="utf-8",errors="replace",bufsize=1,
                                  cwd=cwd,env=clean_launcher_env(env)) as proc:
                for line in proc.stdout:
                    print(line,end="",flush=True); out.write(line); out.flush()
                    clean=line.strip()
                    if clean:
                        memory_pressure|=bool(_EXPLICIT_MEMORY.search(clean))
                        interrupted|=bool(re.search(r"interrupted by user|KeyboardInterrupt|received SIGINT",clean,re.I))
                        tail=(tail+[clean])[-8:]
                        if len(errors)<5 and re.search(r"undefined (?:reference|symbol)|fatal error|error:|CMake Error|not found|Killed",clean,re.I):
                            errors.append(clean)
                code=proc.wait()
        except OSError as e:
            raise RuntimeError(f"{phase} could not start: {e}. Details: {log}") from e
        out.write(f"Exit code: {code}\n")
    if code:
        details="; ".join(errors or tail)
        raise SetupStepError(f"{phase} failed (exit {code}): {details}. Details: {log}",code,memory_pressure,interrupted)

def run_ninja_with_memory_retry(command,jobs,*,log,runner=run_logged,counter=oom_kills):
    """One reduced-parallel retry, using Ninja's intact incremental intermediates.
    Never retry syntax/link errors, user interruption, or an unexplained kill."""
    jobs=max(1,int(jobs));before=counter()
    try:
        return runner([*command,"--parallel",str(jobs)],phase="Ninja build",log=log)
    except SetupStepError as failure:
        after=counter()
        kernel_oom=before is not None and after is not None and after>before
        if jobs<=1 or failure.code in (-2,130) or failure.interrupted or not (failure.memory_pressure or kernel_oom):
            raise
        smaller=max(1,jobs//2)
        print(f"Build ran out of memory; retrying the unfinished Ninja work with {smaller} workers.",flush=True)
        return runner([*command,"--parallel",str(smaller)],phase="Ninja build (reduced-memory retry)",log=log)
