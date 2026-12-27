#!/usr/bin/env python3
"""UNO 2.0.0 native Linux tools-only setup. No original files are downloaded."""
import argparse
import fcntl
import hashlib
import json
import os
import platform
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import tomllib
import time
from uno_setup_diagnostics import clean_launcher_env, runtime_loader_check, run_logged, runtime_symbols_check
from uno_sdk016_linux import SDK_RUNTIME_MODULES, read_policy, runtime_pins, verify_runtime
from pathlib import Path

BUNDLE = Path(__file__).resolve().parent.parent
VERSION = "2.0.0"
INSTALL_REVISION = "2.0.0-x86_64-sdk016-r1"
INPUTS = {
    "game/default.xex": "59b20f599ad6adeec432db533f05f752dc92c4c01e2f6d6c6b382dcf962221a7",
    "game/Uno.xzp": "1f5af8ff9731b943c75f9ac0d9b204737a039cd97f29127b809332f42091f5ae",
    "update/default.xexp": "88a18cfc681d0d0c8de48378f244fe5cf4cabfad8fe467a6a65d3eae6032f645",
    "update/Uno.xzp": "5485b240b1b9128f769217eff4a166ea0beab54365f7010be71d66071e54da54",
}
def xdg(env, default):
    value = os.environ.get(env)
    return Path(value) if value and Path(value).is_absolute() else Path.home()/default
LAUNCHER_DATA = os.environ.get("RECOMPLAUNCHER_DATA")
if LAUNCHER_DATA and not Path(LAUNCHER_DATA).is_absolute():
    raise SystemExit("UNO setup: RECOMPLAUNCHER_DATA must be an absolute path.")
DATA = Path(LAUNCHER_DATA) if LAUNCHER_DATA else xdg("XDG_DATA_HOME", ".local/share")/"uno-recomp"
CACHE = DATA/"cache-v2" if LAUNCHER_DATA else xdg("XDG_CACHE_HOME", ".cache")/"uno-recomp"/"v2"
INSTALL = DATA/"builds"/"Linux"/INSTALL_REVISION
SETTINGS = DATA/"uno_2006-v2.toml"
DLC_MODS = DATA/"DLC"/"Mods" if LAUNCHER_DATA else DATA/"DLC_Mods"

def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

# A same-version tools update may change authored source without replacing any
# runtime DLL/SO. Bind the prepared title to the exact publisher build inputs,
# independently of the player's save and settings directories.
BUILD_INPUTS = BUNDLE/"tools/build-inputs.json"
BUILD_INPUT_STATIC = {
    "CommunityEvents.txt", "UNO-Country-Flags.png", "UNO-Country-Flags.txt", "UNO-Daily-Notes.txt",
    "tools/uno_linux.py", "tools/uno_toolchain.py", "tools/uno_build_jobs.py",
    "Start UNO.sh", "Start UNO", "UNO Settings.sh", "UNO Settings", "SteamOS Setup.sh",
    "tools/uno_linux_picker.py", "tools/uno-python", "tools/uno_deck.py", "tools/uno_linux_settings.py", "tools/uno_linux_launcher.c",
    "recomplauncher-achievements.json",
    "tools/uno_setup_diagnostics.py", "tools/uno_sdk016_linux.py", "tools/uno_linux_update.py",
    "tools/linux-toolchain/sdk016-toolchain-lock.json", "tools/linux-toolchain/clang-016", "tools/linux-toolchain/llvm-016",
    "tools/sdk016/manifest.json", "tools/sdk016/ReXGlue-0.16-Linux-SDK.zip",
    "tools/runtime-overrides/manifest.json", "tools/runtime-overrides/libuno-vr.so", "tools/guide-visual-assets.json",
}
def build_input_manifest():
    if BUILD_INPUTS.is_symlink() or not BUILD_INPUTS.is_file() or BUILD_INPUTS.stat().st_size>1024*1024:
        raise RuntimeError("UNO tools build inventory is missing or invalid; extract the complete release.")
    data=BUILD_INPUTS.read_bytes()
    try: manifest=json.loads(data)
    except (ValueError, UnicodeError) as exc:raise RuntimeError("UNO tools build inventory is malformed.") from exc
    if not isinstance(manifest,dict) or manifest.get("schema")!=1 or not isinstance(manifest.get("files"),dict) or not 1<=len(manifest["files"])<=4096:
        raise RuntimeError("UNO tools build inventory is invalid.")
    return manifest["files"],hashlib.sha256(data).hexdigest()

def verify_build_inputs():
    pins,identity=build_input_manifest()
    wanted=set(BUILD_INPUT_STATIC)
    for p in (BUNDLE/"port").rglob("*"):
        if p.is_symlink():raise RuntimeError("Unexpected link in UNO build inputs: "+p.name)
        if p.is_file():wanted.add(p.relative_to(BUNDLE).as_posix())
    if set(pins)!=wanted:
        raise RuntimeError("UNO tools build inventory differs from the extracted files; extract the complete release.")
    for name,expected in pins.items():
        p=BUNDLE/name
        if not isinstance(expected,str) or not re.fullmatch(r"[0-9a-f]{64}",expected) or p.is_symlink() or any(parent.is_symlink() for parent in p.parents if parent!=BUNDLE and BUNDLE in parent.parents) or not p.is_file() or digest(p)!=expected:
            raise RuntimeError("UNO tools build input is missing or damaged: "+name)
    return identity

def bundle_marker(identity):
    return "bundle-"+identity+".ready"

def installed_bundle_error(path):
    _,identity=build_input_manifest()
    f=path/bundle_marker(identity)
    if not f.is_file() or f.is_symlink() or f.stat().st_size>80 or f.read_text(encoding="ascii").strip()!=identity:
        return "UNO build inputs changed; run Easy Setup or Repair UNO to rebuild the local game."
    return ""

def run(args, **kw):
    kwargs=dict(kw)
    kwargs.setdefault("env",clean_launcher_env())
    subprocess.run([str(x) for x in args], check=True, **kwargs)

def toolchain():
    from uno_toolchain import tools
    return tools()

def sdk_path():
    from uno_toolchain import sdk
    return sdk(CACHE)

SDK_MODULES=SDK_RUNTIME_MODULES
SDK_POLICY_PATH=Path(__file__).resolve().parent/"sdk016/manifest.json"
def sdk_policy():
    return read_policy(SDK_POLICY_PATH)
def modules_at(root):
    root=Path(root); files=[root/n for n in SDK_MODULES]
    missing=[p.name for p in files if not p.is_file() or p.is_symlink()]
    if missing:raise RuntimeError("Missing exact ReXGlue 0.16 runtime files: "+", ".join(missing))
    return files

# All runtime SDK modules are already built together from the exact patched
# source. Do not layer any 0.15 runtime override over that coherent set.
OVERRIDE_ROOT=Path(__file__).resolve().parent/"runtime-overrides"
def verified_overrides():
    policy=sdk_policy()
    manifest=json.loads((OVERRIDE_ROOT/"manifest.json").read_text())
    if (manifest.get("sdk")!="0.16.0" or manifest.get("kind")!="uno-linux-sdk016-vr-qualified"
            or manifest.get("sdk_archive_sha256")!=policy["archive"]["sha256"]
            or not re.fullmatch(r"[0-9a-f]{64}",str(manifest.get("build_receipt_sha256","")))
            or set(manifest.get("sha256",{}))!={"libuno-vr.so"}):
        raise RuntimeError("UNO OpenXR helper has not been rebuilt and verified against this exact 0.16 SDK. No 0.15 helper or runtime will be substituted.")
    name="libuno-vr.so"; expected=manifest["sha256"][name]; path=OVERRIDE_ROOT/name
    if (not isinstance(expected,str) or not re.fullmatch(r"[0-9a-f]{64}",expected)
            or not path.is_file() or path.is_symlink() or digest(path)!=expected):
        raise RuntimeError("UNO 0.16 optional OpenXR helper is missing or damaged.")
    return manifest["sha256"]


def verify_visual_assets():
    guide=BUNDLE/"port/host/thirdparty/rexglue_guide"
    inventory=json.loads((BUNDLE/"tools/guide-visual-assets.json").read_text())
    if inventory.get("schema")!=1 or not isinstance(inventory.get("files"),list):
        raise RuntimeError("Invalid UNO Guide visual asset inventory; extract the full ZIP.")
    seen=set()
    for row in inventory["files"]:
        if not isinstance(row,dict):raise RuntimeError("Invalid UNO Guide visual asset inventory entry; extract the full ZIP.")
        name=row.get("path",""); expected=row.get("sha256","")
        if not isinstance(name,str) or not isinstance(expected,str):raise RuntimeError("Invalid UNO Guide visual asset inventory entry; extract the full ZIP.")
        relative=Path(name)
        if not re.fullmatch(r"(assets/(fonts|keys|icons|gamerpics)/[A-Za-z0-9_.-]+|src/keys/[A-Za-z0-9_.-]+\.inc)",name) or relative.is_absolute() or ".." in relative.parts or name in seen or not re.fullmatch(r"[0-9a-f]{64}",expected):
            raise RuntimeError("Invalid UNO Guide visual asset inventory entry; extract the full ZIP.")
        seen.add(name);f=guide/relative
        if not f.is_file() or f.is_symlink() or f.stat().st_size==0 or digest(f)!=expected:
            raise RuntimeError("UNO package is missing or has a damaged Guide resource: "+name+". Extract the entire ZIP and try again.")
    required=set()
    for file in ("assets.cpp","key_icons.cpp"):
        for name in re.findall(r'^#include "([^"]+)\.inc"',(guide/"src"/file).read_text(),re.MULTILINE):
            if name.startswith("sounds/"):continue
            if "assets/"+name not in seen and "src/"+name+".inc" not in seen:
                raise RuntimeError("UNO package is missing a required Guide resource: "+name+". Extract the entire ZIP and try again.")
            required.add(name)
    if len(required)<100:raise RuntimeError("UNO Guide resource inventory is incomplete.")
    return len(required)

def stage_runtime(sdk_lib,target):
    pins=verified_overrides()
    policy=sdk_policy()
    verify_runtime(sdk_lib,policy)
    for component in modules_at(sdk_lib):
        shutil.copy2(component,target/component.name)
    verify_runtime(target,policy)
    # Optional XR loader is not invoked during installation; its own exact
    # 0.16 binary must be present, but a physical headset is not required.
    shutil.copy2(OVERRIDE_ROOT/"libuno-vr.so",target/"libuno-vr.so")
    if digest(target/"libuno-vr.so")!=pins["libuno-vr.so"]:
        raise RuntimeError("UNO optional OpenXR helper copy failed")


DISCORD_FILES=("libuno_discord_provider.so","libdiscord_partner_sdk.so")
def stage_discord_runtime(port,build,target):
    """Stage only the optional publisher-pinned desktop provider. No SDK download or login."""
    root=Path(port)/"discord-runtime"
    if not (root/"application-id.txt").is_file():return False
    lines=(root/"runtime.sha256").read_text().splitlines()
    if len(lines)!=2:raise RuntimeError("Invalid optional UNO Discord runtime inventory")
    for name in DISCORD_FILES:
        original=root/name; candidate=Path(build)/name
        if not original.is_file() or original.is_symlink() or not candidate.is_file() or candidate.is_symlink():
            raise RuntimeError("Missing configured UNO Discord runtime: "+name)
        h=digest(original)
        if f"{h}  {name}" not in lines or digest(candidate)!=h:
            raise RuntimeError("Configured UNO Discord runtime hash mismatch: "+name)
        shutil.copy2(candidate,Path(target)/name)
        if digest(Path(target)/name)!=h:raise RuntimeError("UNO Discord runtime copy mismatch: "+name)
    return True

def discord_runtime_warning(target):
    # Rich Presence is optional. A missing system audio/desktop dependency
    # must not break installation or launch of the game itself.
    files=[Path(target)/n for n in DISCORD_FILES]
    if not all(f.is_file() for f in files):return
    try:
        runtime_loader_check(files,Path(target))
        print("UNO optional Discord Rich Presence provider dependencies: compatible",flush=True)
    except (RuntimeError,subprocess.TimeoutExpired,OSError) as exc:
        print("UNO optional Discord Rich Presence unavailable: "+str(exc),flush=True)

def check_runtime_overrides(target):
    pins=verified_overrides()
    verify_runtime(target,sdk_policy())
    if not (target/"libuno-vr.so").is_file() or (target/"libuno-vr.so").is_symlink() or digest(target/"libuno-vr.so")!=pins["libuno-vr.so"]:
        raise RuntimeError("UNO 0.16 optional OpenXR helper is outdated or damaged.")


def verify_inputs(stage):
    for rel, expected in INPUTS.items():
        f = stage/rel
        if not f.is_file() or digest(f) != expected:
            raise RuntimeError(f"Unsupported or damaged {rel}; use the original UNO and TU5 files.")

def fix_font(path):
    if not path.is_file() or digest(path) != "4887c317c61d88f9f7115b01248b00aea41a69faeeea7e840099dc5ee271f401": return
    data = bytearray(path.read_bytes())
    for off,value in {32:"1e4966ba",80:"7eccb3b0",132:"c4974675",1722:"0041",
                      9100:"0041",9104:"01da",9133:"01da"}.items():
        raw=bytes.fromhex(value)
        data[off:off+len(raw)] = raw
    if hashlib.sha256(data).hexdigest() != "25cd7907a4517c3294da3daba9e47e101209a6327d8b510539d3c16c16019e8d":
        raise RuntimeError("Could not verify the local font spacing fix.")
    path.write_bytes(data)

def recognized_install(path):
    try:
        return (path.is_dir() and not path.is_symlink() and
                (path/"install-ready.txt").is_file() and not (path/"install-ready.txt").is_symlink() and
                (path/"install-ready.txt").stat().st_size <= 256 and
                (path/"install-ready.txt").read_text().strip()==INSTALL_REVISION and
                all((path/n).is_dir() and not (path/n).is_symlink() for n in ("bin","game","update")))
    except OSError:return False

INSTALL_FILES=("bin/uno_2006_tu5","game/default.xex","game/default.xexp","game/Uno.xzp",
               "update/default.xexp","update/Uno.xzp",*("bin/"+n for n in SDK_MODULES),"bin/libuno-vr.so")
OPTIONAL_FILES=tuple("bin/"+n for n in DISCORD_FILES)

def write_install_receipt(path):
    names=list(INSTALL_FILES)
    configured=(BUNDLE/"port/discord-runtime/application-id.txt").is_file()
    if configured or any((path/n).exists() for n in OPTIONAL_FILES):names.extend(OPTIONAL_FILES)
    rows=[]
    for n in names:
        f=path/n
        if f.parent.is_symlink() or f.is_symlink() or not f.is_file() or f.stat().st_size<=0:
            raise RuntimeError("Invalid installed file: "+n)
        rows.append(f"{digest(f)} {f.stat().st_size} {n}")
    (path/"install-integrity.sha256").write_text("\n".join(rows)+"\n",encoding="ascii")

def install_receipt_error(path,verify_hashes=False):
    receipt=path/"install-integrity.sha256"
    if not receipt.exists() and not receipt.is_symlink():
        return "install-integrity.sha256 (missing integrity receipt)" if verify_hashes else ""
    if receipt.is_symlink() or not receipt.is_file() or receipt.stat().st_size>32768:
        return "install-integrity.sha256 (unreadable receipt)"
    seen=set()
    for row in receipt.read_text(encoding="ascii").splitlines():
        columns=row.split()
        if len(columns)!=3 or not re.fullmatch(r"[a-f0-9]{64}",columns[0]) or not re.fullmatch(r"[1-9][0-9]{0,19}",columns[1]):
            return "install-integrity.sha256 (invalid entry)"
        expected,length,name=columns
        if name not in INSTALL_FILES+OPTIONAL_FILES or name in seen:
            return "install-integrity.sha256 (unknown or duplicate entry)"
        seen.add(name)
        f=path/name
        if f.parent.is_symlink() or f.is_symlink() or not f.is_file() or f.stat().st_size!=int(length):
            return name+" (size or file type differs from install receipt)"
        if verify_hashes and digest(f)!=expected:return name+" (SHA-256 differs from install receipt)"
    configured=(BUNDLE/"port/discord-runtime/application-id.txt").is_file()
    expected_optional=set(OPTIONAL_FILES) if configured else set()
    if not set(INSTALL_FILES)<=seen or (configured and not expected_optional<=seen) or len(seen.intersection(OPTIONAL_FILES)) not in (0,len(OPTIONAL_FILES)):
        return "install-integrity.sha256 (incomplete inventory)"
    return ""

def ready_error(path,verify_hashes=False):
    try:
        if not recognized_install(path):return "install-ready.txt (missing or unrecognized UNO install marker)"
        for name in INSTALL_FILES:
            f=path/name
            if not f.is_file() or f.stat().st_size==0:return name
        check_runtime_overrides(path/"bin")
        problem=installed_bundle_error(path)
        if problem:return problem
        return install_receipt_error(path,verify_hashes)
    except (OSError,ValueError,RuntimeError) as e:return str(e)

def ready():return not ready_error(INSTALL)

def activate_prepared(stage,destination,repair_existing):
    problem=ready_error(stage,True)
    if problem:raise RuntimeError("Prepared staging is incomplete: "+problem)
    backup=None
    if repair_existing:
        if not recognized_install(destination) or not ready_error(destination,True):
            raise RuntimeError("Install changed during the repair; existing folder left untouched.")
        backup=destination.with_name(destination.name+".repair-backup-"+str(time.time_ns()))
        if backup.exists() or backup.is_symlink():raise RuntimeError("Repair backup already exists; no files changed.")
        destination.rename(backup)
    elif destination.exists() or destination.is_symlink():
        raise RuntimeError("A new install appeared during setup; existing folder left untouched.")
    try:stage.rename(destination)
    except OSError as e:
        if backup is not None:
            try:backup.rename(destination)
            except OSError as rollback:raise RuntimeError(f"Activation failed: {e}. Existing files retained at {backup}; rollback failed: {rollback}") from e
        raise
    if backup is not None:print(f"Repair complete; previous install preserved at {backup}",flush=True)
    return backup

def elf_requirements(path):
    readelf = shutil.which("readelf")
    if not readelf:
        return {}
    result = subprocess.run([readelf,"--wide","--version-info",str(path.absolute())],
                            check=True,capture_output=True,text=True,env={**os.environ,"LC_ALL":"C"})
    _, sep, needs = result.stdout.partition("Version needs section")
    if not sep:
        return {}
    found = {}
    for family, version in re.findall(r"\bName:\s+(GLIBCXX|GLIBC)_(\d+(?:\.\d+)+)\b", needs):
        number=tuple(int(n) for n in version.split("."))
        found[family]=max(found.get(family,()),number)
    return found

def format_version(version):
    return ".".join(str(n) for n in version)

def check_installed_abi():
    receipt=INSTALL/"abi-requirements.json"
    if not receipt.is_file() or receipt.stat().st_size>4096:
        return
    expected=json.loads(receipt.read_text()).get("GLIBC")
    host=os.confstr("CS_GNU_LIBC_VERSION")
    if expected and re.fullmatch(r"\d+(?:\.\d+)+",expected) and host and host.startswith("glibc "):
        required=tuple(int(n) for n in expected.split("."))
        actual=tuple(int(n) for n in host.split()[1].split("."))
        if actual<required:
            raise RuntimeError(f"This locally built UNO needs glibc {expected}; this system has {format_version(actual)}. "
                               "Rebuild using a toolchain that targets this system.")

def check_platform():
    if sys.platform != "linux" or platform.machine() not in ("x86_64","amd64"):
        raise RuntimeError("This build targets native 64-bit x86 Linux.")
    host=os.confstr("CS_GNU_LIBC_VERSION")
    if not host or not host.startswith("glibc ") or tuple(map(int,host.split()[1].split(".")))<(2,38):
        raise RuntimeError("UNO 0.16 requires glibc 2.38 or newer and a compatible GNU C++ runtime. Update Linux/SteamOS rather than copying system libraries.")

def progress(fraction, label):
    if LAUNCHER_DATA or os.environ.get("RECOMPLAUNCHER")=="1" or os.environ.get("UNO_STANDALONE_PROGRESS")=="1":
        print(f"progress {fraction:.2f} {label}",flush=True)
    else:
        print(label,flush=True)

def setup(game, tu):
    check_platform()
    INSTALL.parent.mkdir(parents=True, exist_ok=True)
    with (INSTALL.parent/".setup.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if not ready_error(INSTALL,True): print(f"Already prepared: {INSTALL}"); return
        repair_existing=False
        if INSTALL.exists() or INSTALL.is_symlink():
            if not recognized_install(INSTALL):raise RuntimeError(f"Existing unrecognized folder was left untouched: {INSTALL}")
            repair_existing=True
            print(f"Repairing recognized UNO installation ({ready_error(INSTALL,True)}). Existing files are retained until the fresh build succeeds.",flush=True)
        # Existing verified local installations do not need the original source
        # files to stay at their original paths. Resolve the selected inputs
        # only when this exact bundle actually needs a fresh build or repair.
        try:
            game,tu=Path(game).expanduser().resolve(strict=True),Path(tu).expanduser().resolve(strict=True)
        except OSError as exc:
            raise RuntimeError("UNO needs the original game and Title Update 5 to build or repair. Reselect the moved or missing files; existing data was not replaced.") from exc
        if game.name.lower()=="default.xex":game=game.parent
        if tu.name.lower()=="default.xexp":tu=tu.parent
        identity=verify_build_inputs()
        verify_visual_assets()
        # Reject damaged package runtimes before invoking a compiler or
        # processing the player's input. The manifest is part of this ZIP.
        verified_overrides()
        progress(0.02,"Checking for compatible Linux tools; only missing tools will be downloaded...")
        # Keep detailed logs outside temporary staging, even when Ninja fails.
        diagnostics=DATA/"logs"/f"setup-{time.time_ns()}.log"
        compiler, cc, cmake, ninja = toolchain()
        # Confirm SDK, libc/libstdc++, and the actual linker before copying or
        # translating the player's files; report the exact diagnostic.
        sdk=sdk_path()
        runtime_loader_check(modules_at(sdk/"lib"),sdk/"lib")
        from uno_toolchain import cmake_abi_flags
        abi_flags=cmake_abi_flags(compiler)
        with tempfile.TemporaryDirectory(prefix=".uno-stage-",dir=INSTALL.parent) as root:
            root = Path(root)
            stage=root/"prepared"; stage.mkdir()
            progress(0.16,"Checking your UNO copy and Title Update 5...")
            extractor = root/"uno-extract"
            run_logged([compiler,"-std=c++23","-O2","-I",BUNDLE/"port/host/src",BUNDLE/"port/src/uno_linux_prepare.cpp","-o",extractor],
                       phase="UNO copy-validator compilation",log=diagnostics)
            run_logged([extractor,game,tu,stage],phase="UNO game and Title Update input validation",log=diagnostics)
            verify_inputs(stage)
            fix_font(stage/"game/XArialUni.ttf")
            # Resolve the exact final overlay runtimes before codegen/Ninja.
            # A working stock SDK alone is insufficient after driver overrides.
            target=stage/"bin"; target.mkdir()
            stage_runtime(sdk/"lib",target)
            check_runtime_overrides(target)
            runtime_loader_check(modules_at(target),target)
            print("UNO staged runtime dependency preflight passed.",flush=True)
            shutil.copytree(BUNDLE/"port",stage/"port")
            port=stage/"port"; build=root/"build"
            progress(0.37,"Applying Title Update 5 and translating UNO locally...")
            assets=port/"assets"; assets.mkdir()
            shutil.copy2(stage/"game/default.xex",assets/"default.xex")
            shutil.copy2(stage/"update/default.xexp",assets/"default.xexp")
            run_logged([sdk/"bin/rexglue","codegen",port/"uno_2006_tu5_manifest.toml"],phase="ReXGlue codegen",log=diagnostics)
            if not (port/"generated/default/sources.cmake").is_file():
                raise RuntimeError("ReXGlue did not produce a source list.")
            progress(0.54,"Compiling UNO locally (may take a few minutes to complete)...")
            config=[cmake,"-S",port,"-B",build,"-G","Ninja","-DCMAKE_BUILD_TYPE=Release",
                    "-DCMAKE_PREFIX_PATH="+str(sdk), "-DCMAKE_C_COMPILER="+cc,
                    "-DCMAKE_CXX_COMPILER="+compiler,"-DCMAKE_MAKE_PROGRAM="+ninja,"-DUNO_FULL_HOST=ON",*abi_flags]
            archiver=Path(compiler).parent/"llvm-ar"
            indexer=Path(compiler).parent/"llvm-ranlib"
            if archiver.is_file() and indexer.is_file():
                config += ["-DCMAKE_AR="+str(archiver),"-DCMAKE_RANLIB="+str(indexer)]
            run_logged(config,phase="CMake configuration",log=diagnostics)
            from uno_build_jobs import build_jobs
            jobs=str(build_jobs())
            print(f"Using {jobs} parallel build jobs (CPU and available memory).",flush=True)
            from uno_setup_diagnostics import run_ninja_with_memory_retry
            run_ninja_with_memory_retry([cmake,"--build",build,"--target","uno_2006_tu5"],jobs,log=diagnostics)
            progress(0.93,"Verifying the local build and putting the runtime in place...")
            shutil.copy2(build/"uno_2006_tu5",target)
            for name in ("CommunityEvents.txt","UNO-Country-Flags.png","UNO-Country-Flags.txt","UNO-Daily-Notes.txt"):
                shutil.copy2(BUNDLE/name,target)
            if stage_discord_runtime(port,build,target):discord_runtime_warning(target)
            abi={}
            for component in [target/"uno_2006_tu5",*modules_at(target)]:
                for lib, version in elf_requirements(component).items():abi[lib]=max(version,abi.get(lib,()))
            if abi:
                data={key:format_version(value) for key,value in sorted(abi.items())}
                (stage/"abi-requirements.json").write_text(json.dumps(data)+"\n")
                print("This build requires " + ", ".join(f"{key} {value}" for key,value in data.items()))
            # Check the exact linked executable plus both runtime libraries before
            # declaring setup ready. This catches GLIBC/GLIBCXX and missing libs.
            runtime_loader_check([target/"uno_2006_tu5",*modules_at(target)],target)
            write_install_receipt(stage)
            # Write both markers only after the executable/runtime were verified.
            (stage/bundle_marker(identity)).write_text(identity+"\n",encoding="ascii")
            (stage/"install-ready.txt").write_text(INSTALL_REVISION+"\n")
            for name in ("Avatars","Music","logs","userdata","cache"):
                (DATA/name).mkdir(parents=True, exist_ok=True)
            DLC_MODS.mkdir(parents=True, exist_ok=True)
            activate_prepared(stage,INSTALL,repair_existing)
            progress(1.0,"UNO is ready to play.")
            print(f"UNO is ready at {INSTALL}")

def standalone_setup_if_needed(full_verify=False):
    problem=ready_error(INSTALL,full_verify)
    if not problem:return True
    from uno_linux_picker import PickerCancelled, select_inputs, setup_with_progress, ensure_setup_tk
    if LAUNCHER_DATA or os.environ.get("RECOMPLAUNCHER")=="1":
        raise RuntimeError("UNO installation needs repair: "+problem+". Open Easy Setup in RecompLauncher to repair.")
    if (INSTALL.exists() or INSTALL.is_symlink()) and not recognized_install(INSTALL):
        raise RuntimeError(f"Existing unrecognized folder was left untouched: {INSTALL}")
    # Do this after ready/install-owner checks so an already built game
    # never requests an interpreter or downloads merely for GUI support.
    ensure_setup_tk(BUNDLE,sys.argv[1:])
    selected=None
    if recognized_install(INSTALL):
        try:
            verify_inputs(INSTALL)
            selected=(INSTALL/"game",INSTALL/"update")
        except (RuntimeError,OSError):pass
    try:
        if selected is None:selected=select_inputs()
    except PickerCancelled:
        print("Setup canceled. No files were changed.")
        return False
    if selected:
        ok=setup_with_progress(Path(__file__).resolve(),*selected,DATA/"logs"/"setup.log")
        if ok is False:return False
        if ok is None:setup(*selected)
    elif sys.stdin.isatty():
        setup(input("Path to your UNO package or extracted folder: ").strip(),
              input("Path to your Title Update 5 package or extracted folder: ").strip())
    else:
        raise RuntimeError("Run Start UNO.sh setup --game PATH --tu5 PATH")
    return not ready_error(INSTALL,full_verify)

def play():
    check_platform()
    if not standalone_setup_if_needed():return
    check_installed_abi()
    installed=INSTALL/"bin"
    runtime_loader_check([installed/"uno_2006_tu5",*modules_at(installed)],installed)
    from uno_linux_update import latest_installed, owned_by_launcher
    update_root=DATA/"standalone-updates"
    if not owned_by_launcher() and os.geteuid()!=0 and os.environ.get("UNO_DISABLE_NETWORK_UPDATES")!="1":
        try:
            if not os.environ.get("UNO_STANDALONE_REDIRECTED"):
                next_tools=latest_installed(update_root,VERSION)
                if next_tools:
                    child=os.environ.copy()
                    child["UNO_STANDALONE_REDIRECTED"]="1"
                    os.execve(sys.executable,[sys.executable,str(next_tools/"tools/uno_linux.py"),"play"],child)
            update=BUNDLE/"tools/uno_linux_update.py"
            subprocess.Popen([sys.executable,update,"--root",update_root,"--prepared",INSTALL,"--current",VERSION],
                             stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,
                             start_new_session=True,close_fds=True)
        except OSError:
            pass  # Update problems never stop the currently working game.
    for name in ("Avatars","Music","logs","userdata"): (DATA/name).mkdir(parents=True, exist_ok=True)
    DLC_MODS.mkdir(parents=True, exist_ok=True)
    env=clean_launcher_env()
    env["UNO_LINUX_DATA"]=str(DATA)
    env["UNO_SETTINGS_TOOL_ROOT"]=str(BUNDLE)
    if not LAUNCHER_DATA:
        env["UNO_LEGACY_SETTINGS_FILE"]=str(DATA/"uno_2006.toml")
        env["UNO_V2_SETTINGS_FILE"]=str(SETTINGS)
    exe=INSTALL/"bin/uno_2006_tu5"
    # Setup stages the runtime and Xenos here. Launch must still work offline
    # when the compiler and original SDK cache exist only in a build container.
    env["LD_LIBRARY_PATH"]=str(exe.parent)+((":"+env["LD_LIBRARY_PATH"]) if env.get("LD_LIBRARY_PATH") else "")
    os.chdir(exe.parent)
    os.execve(exe,[str(exe),"--gpu.driver=vulkan",f"--game_data_root={INSTALL/'game'}",f"--update_data_root={INSTALL/'update'}",f"--title.metadata_root={INSTALL/'game'}",f"--app.root={DATA}",f"--app.user_root={DATA/'userdata'}",f"--app.cache_root={CACHE}",f"--app.config_file={SETTINGS}",f"--app.log_root={DATA/'logs'}"],env)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    cmd=parser.add_subparsers(dest="command")
    prep=cmd.add_parser("setup")
    prep.add_argument("--game",required=True); prep.add_argument("--tu5",required=True)
    cmd.add_parser("play"); cmd.add_parser("doctor"); cmd.add_parser("verify"); cmd.add_parser("repair")
    opts=parser.parse_args()
    if opts.command=="repair":
        check_platform()
        if standalone_setup_if_needed(True):print("UNO installation verified.")
        return
    if opts.command=="verify":
        problem=ready_error(INSTALL,True)
        if problem:raise RuntimeError("UNO installation needs repair: "+problem)
        print("UNO installation verified.")
        return
    if opts.command=="doctor":
        check_platform()
        print("Guide visual resources:",verify_visual_assets(),"verified")
        print("Linux architecture: x86_64"); print("Toolchain:", *toolchain())
        p=sdk_path()
        print("SDK:",p)
        from uno_toolchain import cmake_abi_flags
        compiler=toolchain()[0]
        print("SDK standard-library and linker flags:",*cmake_abi_flags(compiler))
        runtime_loader_check(modules_at(p/"lib"),p/"lib")
        with tempfile.TemporaryDirectory(prefix="uno-sdk016-doctor-") as tmp:
            stage_runtime(p/"lib",Path(tmp))
            runtime_loader_check(modules_at(Path(tmp)),Path(tmp))
            check_runtime_overrides(Path(tmp))
        print("UNO 0.16 SDK and pinned SDL/input/UI/mono/optional VR runtime dependencies: compatible (headset runtime not required)")
        if ready():
            check_installed_abi()
            print("Prepared UNO:",INSTALL)
            runtime_loader_check([INSTALL/"bin/uno_2006_tu5",*modules_at(INSTALL/"bin")],INSTALL/"bin")
            discord_runtime_warning(INSTALL/"bin")
        run([p/"bin/rexglue","--version"])
        return
    if opts.command=="setup": setup(opts.game,opts.tu5)
    else: play()
if __name__=="__main__":
    try: main()
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as e:
        sys.exit(f"UNO setup: {e}")
