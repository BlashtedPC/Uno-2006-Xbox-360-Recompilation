#!/usr/bin/env python3
"""Opt-in per-user native UNO desktop shortcut and ABI checks; no Steam settings edits."""
import argparse
import os
import platform
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

def xdg():
    value = os.environ.get("XDG_DATA_HOME")
    return Path(value) if value and Path(value).is_absolute() else Path.home()/".local/share"

def single_line(value):
    value = str(value)
    if any(c in value for c in "\0\r\n"):
        raise ValueError("Paths must not contain a newline.")
    return value

def desk_exec(path):
    # Exec field-code escaping, then Exec token quoting, then desktop key escaping.
    value = single_line(path)
    if "%" in value:
        raise ValueError("XDG data path must not contain % for a reliable desktop launch.")
    value = "".join("\\" + c if c in '\\\"\x60$' else c for c in value)
    return '"' + value.replace("\\", "\\\\") + '"'

def exclusive_write(path, value, mode):
    with path.open("x", encoding="utf-8", newline="\n") as f:
        f.write(value)
        os.fchmod(f.fileno(), mode)

def install(bundle, python, tool_bin, sdk):
    start = (bundle/"Start UNO.sh").resolve(strict=True)
    script = (bundle/"tools/uno_linux.py").resolve(strict=True)
    data = xdg()
    wrappers = data/"uno-recomp"/"shortcuts"
    applications = data/"applications"
    wrapper = wrappers/"uno-gaming-play"
    desktop = applications/"uno-recomp-native.desktop"
    for path in (wrapper, desktop, start, script, python):
        single_line(path)
    if wrapper.exists() or wrapper.is_symlink() or desktop.exists() or desktop.is_symlink():
        raise FileExistsError("UNO shortcut files already exist; the existing files were not modified.")
    text = "#!/bin/sh\nset -eu\n"
    if tool_bin:
        text += "export PATH=" + shlex.quote(single_line(tool_bin)) + ':"$PATH"\n'
    if sdk:
        text += "export UNO_REXSDK=" + shlex.quote(single_line(sdk)) + "\n"
    text += "exec " + shlex.join([single_line(python), single_line(script), "play"]) + "\n"
    entry = ("[Desktop Entry]\nType=Application\nName=UNO (2006) Recompilation\n"
             "Comment=Play your locally prepared native Linux copy of UNO\n"
             f"Exec={desk_exec(wrapper)}\nIcon=applications-games\nTerminal=false\nCategories=Game;\n")
    for parent in (wrappers, applications):
        parent.mkdir(parents=True, exist_ok=True)
    exclusive_write(wrapper, text, 0o755)
    try:
        exclusive_write(desktop, entry, 0o644)
    except OSError:
        wrapper.unlink()
        raise
    return wrapper, desktop

def inspect(p):
    output = subprocess.check_output([shutil.which("readelf") or "readelf", "--version-info", p], text=True)
    import re
    glibc = {tuple(map(int, m.split("."))) for m in re.findall(r"\bGLIBC_(\d+(?:\.\d+)+)\b", output)}
    return max(glibc) if glibc else ()

def doctor(sdk, tool_bin):
    ok = True
    if sys.platform != "linux" or platform.machine() != "x86_64":
        raise RuntimeError("Native Steam Deck builds require Linux x86-64.")
    libc = os.confstr("CS_GNU_LIBC_VERSION") or "unknown"
    print("Host libc:", libc)
    host = tuple(map(int, libc.split()[-1].split("."))) if libc.startswith("glibc ") else ()
    if not host or host < (2,35):
        print("ERROR: official ReXGlue v0.10.0 Release runtime needs glibc >= 2.35.",file=sys.stderr)
        ok = False
    if sys.version_info < (3,11):
        print("ERROR: Python >= 3.11 required (tomllib/hashlib.file_digest).",file=sys.stderr)
        ok = False
    env = os.environ.copy()
    if tool_bin:
        env["PATH"] = str(tool_bin)+os.pathsep+env.get("PATH","")
    for name, choices in [
        ("CXX", [env.get("CXX"),"clang++-21","clang++-20","clang++-19","clang++"]),
        ("CC", [env.get("CC"),"clang-21","clang-20","clang-19","clang"]),
        ("cmake", ["cmake"]), ("ninja", ["ninja"]),
    ]:
        found = next((shutil.which(c, path=env.get("PATH")) for c in choices if c and shutil.which(c, path=env.get("PATH"))),None)
        if not found:
            print(f"ERROR: {name} unavailable.",file=sys.stderr)
            ok=False
            continue
        print(f"{name}: {found}")
        test = subprocess.run([found,"--version"],env=env,stdout=subprocess.DEVNULL)
        if test.returncode: ok=False
        if name=="CXX" and test.returncode==0:
            with tempfile.TemporaryDirectory(prefix="uno-deck-doctor-") as folder:
                source=Path(folder)/"cxx23.cpp"
                source.write_text("#include <expected>\n#include <filesystem>\nint main(){std::expected<int,int> n=0;return *n;}\n")
                test = subprocess.run([found,"-std=c++23",str(source),"-o",str(Path(folder)/"probe")],env=env)
                if test.returncode:
                    print("ERROR: C++23 compiler/sysroot/linker probe failed.",file=sys.stderr)
                    ok=False
    if sdk:
        for rel in ("bin/rexglue","lib/librexruntime.so","lib/librexgpu-xenos.so"):
            p=sdk/rel
            if not p.is_file():
                print(f"ERROR: SDK missing {rel}.",file=sys.stderr)
                ok=False
            elif shutil.which("readelf"):
                required=inspect(p)
                print(f"{rel} requires glibc", ".".join(map(str,required)) or "unknown")
                if required>host: ok=False
        if ok:
            print("Check a trusted SDK's codegen and dynamic dependencies with Start UNO.sh doctor (uses UNO_REXSDK).")
    else:
        print("SDK dependency check skipped; use --sdk /path/to/verified/linux-amd64.")
    return ok

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("action", choices=["doctor","install-shortcut"])
    p.add_argument("--bundle",type=Path,default=Path(__file__).resolve().parent.parent)
    p.add_argument("--python",type=Path,default=Path(sys.executable))
    p.add_argument("--toolchain-bin",type=Path)
    p.add_argument("--sdk",type=Path)
    args=p.parse_args()
    try:
        tool_bin=args.toolchain_bin.expanduser().resolve(strict=True) if args.toolchain_bin else None
        sdk=args.sdk.expanduser().resolve(strict=True) if args.sdk else None
        if args.action=="doctor":
            return 0 if doctor(sdk,tool_bin) else 1
        wrapper, desktop=install(args.bundle,args.python.expanduser().resolve(strict=True),tool_bin,sdk)
        print(f"Desktop shortcut: {desktop}\nNon-Steam Game target: {wrapper}")
        return 0
    except (OSError,ValueError,RuntimeError,subprocess.CalledProcessError) as exc:
        p.exit(1,f"UNO Steam Deck: {exc}\n")

if __name__=="__main__":
    sys.exit(main())
