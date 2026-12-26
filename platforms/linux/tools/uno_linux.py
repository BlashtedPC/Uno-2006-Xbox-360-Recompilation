#!/usr/bin/env python3
"""UNO 1.6.3 native Linux tools-only setup. No original files are downloaded."""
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
from pathlib import Path

BUNDLE = Path(__file__).resolve().parent.parent
VERSION = "1.6.3"
INSTALL_REVISION = "1.6.3-x86_64-r1"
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
CACHE = DATA/"cache" if LAUNCHER_DATA else xdg("XDG_CACHE_HOME", ".cache")/"uno-recomp"
INSTALL = DATA/"builds"/"Linux"/INSTALL_REVISION
SETTINGS = DATA/"uno_2006.toml"

def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

def run(args, **kw):
    subprocess.run([str(x) for x in args], check=True, **kw)

def toolchain():
    from uno_toolchain import tools
    return tools()

def sdk_path():
    from uno_toolchain import sdk
    return sdk(CACHE)

def runtime_variant():
    """An optional UNO runtime variant bundled alongside the unmodified SDK tools."""
    folder=BUNDLE/"runtime"/"linux-amd64"
    receipt=folder/"variant.json"
    if not folder.exists():
        return None, None, None, frozenset()
    if not receipt.is_file() or receipt.stat().st_size>8192:
        raise RuntimeError("The packaged UNO Linux runtime is missing its build receipt.")
    data=json.loads(receipt.read_text())
    library=folder/"librexruntime.so"
    allowed={"sdr_accessibility","mono_audio","webcam","hdr","vrr_preference"}
    capabilities=data.get("capabilities")
    sha=data.get("librexruntime_sha256")
    if (data.get("sdk")!="0.10.0" or not isinstance(capabilities,list)
            or not all(isinstance(x,str) and x in allowed for x in capabilities)
            or not isinstance(sha,str) or not re.fullmatch(r"[0-9a-f]{64}",sha)
            or not library.is_file() or library.is_symlink() or digest(library)!=sha):
        raise RuntimeError("The packaged UNO Linux runtime does not match its verified build receipt.")
    with library.open("rb") as f:
        magic=f.read(20)
    if len(magic)!=20 or magic[:6]!=b"\x7fELF\x02\x01" or magic[18:20]!=b"\x3e\x00":
        raise RuntimeError("The packaged UNO Linux runtime is not a 64-bit x86 ELF.")
    if "hdr" not in capabilities and "vrr_preference" not in capabilities:
        return library,None,None,frozenset(capabilities)
    def verified_file(relative,expected):
        p=folder/relative
        if (not isinstance(expected,str) or not re.fullmatch(r"[0-9a-f]{64}",expected)
                or not p.is_file() or p.is_symlink() or folder.resolve() not in p.resolve().parents
                or digest(p)!=expected):
            raise RuntimeError(f"The paired Vulkan runtime file {relative} did not pass verification.")
        return p
    plugin=verified_file("librexgpu-xenos.so",data.get("xenos_sha256"))
    headers=data.get("paired_headers")
    required={"include/rex/ui/vulkan/instance.h","include/rex/ui/vulkan/presenter.h"}
    if not isinstance(headers,dict) or set(headers)!=required:
        raise RuntimeError("The paired Vulkan runtime is missing its build-header receipts.")
    for name,expected in headers.items(): verified_file(name,expected)
    return library,plugin,folder/"include",frozenset(capabilities)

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

def ready():
    return all((INSTALL/p).is_file() for p in ("install-ready.txt", "bin/uno_2006",
                                                 "bin/librexruntime.so", "bin/librexgpu-xenos.so",
                                                 "game/default.xex", "update/default.xexp"))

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

def progress(fraction, label):
    if LAUNCHER_DATA or os.environ.get("RECOMPLAUNCHER")=="1" or os.environ.get("UNO_STANDALONE_PROGRESS")=="1":
        print(f"progress {fraction:.2f} {label}",flush=True)
    else:
        print(label,flush=True)

def setup(game, tu):
    check_platform()
    runtime, plugin, paired_headers, capabilities = runtime_variant()
    game, tu = Path(game).expanduser().resolve(strict=True), Path(tu).expanduser().resolve(strict=True)
    if game.name.lower()=="default.xex": game=game.parent
    if tu.name.lower()=="default.xexp": tu=tu.parent
    INSTALL.parent.mkdir(parents=True, exist_ok=True)
    with (INSTALL.parent/".setup.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if ready(): print(f"Already prepared: {INSTALL}"); return
        if INSTALL.exists(): raise RuntimeError(f"Existing incomplete install was left untouched: {INSTALL}")
        progress(0.02,"Checking for compatible Linux tools; only missing tools will be downloaded...")
        compiler, cc, cmake, ninja = toolchain()
        with tempfile.TemporaryDirectory(prefix=".uno-stage-",dir=INSTALL.parent) as root:
            root = Path(root)
            stage=root/"prepared"; stage.mkdir()
            progress(0.16,"Checking your UNO copy and Title Update 5...")
            extractor = root/"uno-extract"
            run([compiler,"-std=c++23","-O2",BUNDLE/"port/src/uno_linux_prepare.cpp","-o",extractor])
            run([extractor,game,tu,stage])
            verify_inputs(stage)
            fix_font(stage/"game/XArialUni.ttf")
            sdk=sdk_path()
            shutil.copytree(BUNDLE/"port",stage/"port")
            port=stage/"port"; build=root/"build"
            progress(0.37,"Applying Title Update 5 and translating UNO locally...")
            run([sdk/"bin/rexglue","codegen",port/"uno_2006_tu5_manifest.toml"],cwd=port)
            run([sys.executable,port/"generated/uno_linux_align.py",
                 port/"generated/default/uno_2006_tu5_pch.h"])
            if not (port/"generated/default/sources.cmake").is_file():
                raise RuntimeError("ReXGlue did not produce a source list.")
            progress(0.54,"Compiling UNO locally (may take a few minutes to complete)...")
            camera_option="-DUNO_LINUX_CAPTURE_BRIDGE=" + ("ON" if "webcam" in capabilities else "OFF")
            config=[cmake,"-S",port,"-B",build,"-G","Ninja","-DCMAKE_BUILD_TYPE=Release",
                    "-DCMAKE_PREFIX_PATH="+str(sdk), "-DCMAKE_C_COMPILER="+cc,
                    "-DCMAKE_CXX_COMPILER="+compiler,"-DCMAKE_MAKE_PROGRAM="+ninja,camera_option]
            if paired_headers: config.append("-DUNO_LINUX_RUNTIME_INCLUDE="+str(paired_headers))
            archiver=Path(compiler).parent/"llvm-ar"
            indexer=Path(compiler).parent/"llvm-ranlib"
            if archiver.is_file() and indexer.is_file():
                config += ["-DCMAKE_AR="+str(archiver),"-DCMAKE_RANLIB="+str(indexer)]
            run(config)
            jobs=str(min(6,os.cpu_count() or 2))
            run([cmake,"--build",build,"--target","uno_2006_tu5","--parallel",jobs])
            progress(0.93,"Verifying the local build and putting the runtime in place...")
            target=stage/"bin"; target.mkdir()
            shutil.copy2(build/"uno_2006",target)
            for name in ("CommunityEvents.txt","UNO-Country-Flags.png","UNO-Country-Flags.txt","UNO-Daily-Notes.txt"):
                shutil.copy2(BUNDLE/name,target)
            shutil.copy2(runtime or sdk/"lib"/"librexruntime.so",target/"librexruntime.so")
            shutil.copy2(plugin or sdk/"lib"/"librexgpu-xenos.so",target/"librexgpu-xenos.so")
            if runtime:
                print("Installed UNO runtime features: " + ", ".join(sorted(capabilities)))
            abi = {}
            for component in ("uno_2006","librexruntime.so","librexgpu-xenos.so"):
                for lib, version in elf_requirements(target/component).items():
                    abi[lib]=max(version,abi.get(lib,()))
            if abi:
                data={key:format_version(value) for key,value in sorted(abi.items())}
                (stage/"abi-requirements.json").write_text(json.dumps(data)+"\n")
                print("This build requires " + ", ".join(f"{key} {value}" for key,value in data.items()))
            (stage/"install-ready.txt").write_text(INSTALL_REVISION+"\n")
            for name in ("Avatars","DLC","Music","logs","userdata","cache"):
                (DATA/name).mkdir(parents=True, exist_ok=True)
            stage.rename(INSTALL)
            progress(1.0,"UNO is ready to play.")
            print(f"UNO is ready at {INSTALL}")

def play():
    check_platform()
    if not ready():
        from uno_linux_picker import PickerCancelled, select_inputs, setup_with_progress
        if LAUNCHER_DATA or os.environ.get("RECOMPLAUNCHER")=="1":
            raise RuntimeError("UNO needs to be built first. Open Easy Setup in RecompLauncher.")
        try:
            selected=select_inputs()
        except PickerCancelled:
            print("Setup canceled. No files were changed.")
            return
        if selected:
            ok=setup_with_progress(Path(__file__).resolve(),*selected,DATA/"logs"/"setup.log")
            if ok is False: return
            if ok is None: setup(*selected)
        elif sys.stdin.isatty():
            setup(input("Path to your UNO package or extracted folder: ").strip(),
                  input("Path to your Title Update 5 package or extracted folder: ").strip())
        else:
            raise RuntimeError("First run: Start UNO.sh setup --game PATH --tu5 PATH")
    check_installed_abi()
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
    for name in ("Avatars","DLC","Music","logs","userdata"): (DATA/name).mkdir(parents=True, exist_ok=True)
    env=os.environ.copy()
    env["UNO_LINUX_DATA"]=str(DATA)
    env["UNO_SETTINGS_TOOL_ROOT"]=str(BUNDLE)
    exe=INSTALL/"bin/uno_2006"
    # Setup stages the runtime and Xenos here. Launch must still work offline
    # when the compiler and original SDK cache exist only in a build container.
    env["LD_LIBRARY_PATH"]=str(exe.parent)+((":"+env["LD_LIBRARY_PATH"]) if env.get("LD_LIBRARY_PATH") else "")
    os.chdir(exe.parent)
    os.execve(exe,[str(exe),f"--game_data_root={INSTALL/'game'}",
              f"--update_data_root={INSTALL/'update'}",f"--log_file={DATA/'logs/uno_2006.log'}"],env)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    cmd=parser.add_subparsers(dest="command")
    prep=cmd.add_parser("setup")
    prep.add_argument("--game",required=True); prep.add_argument("--tu5",required=True)
    cmd.add_parser("play"); cmd.add_parser("doctor")
    opts=parser.parse_args()
    if opts.command=="doctor":
        check_platform()
        print("Linux architecture: x86_64"); print("Toolchain:", *toolchain())
        p=sdk_path()
        print("SDK:",p)
        library, _plugin, _headers, capabilities=runtime_variant()
        if library: print("UNO runtime features:",", ".join(sorted(capabilities)))
        if ready():
            check_installed_abi()
            print("Prepared UNO:",INSTALL)
            for name in ("uno_2006","librexruntime.so","librexgpu-xenos.so"):
                requirements=elf_requirements(INSTALL/"bin"/name)
                if requirements:
                    print(name + ":", ", ".join(f"{k} {format_version(v)}" for k,v in sorted(requirements.items())))
        run([p/"bin/rexglue","--version"])
        return
    if opts.command=="setup": setup(opts.game,opts.tu5)
    else: play()
if __name__=="__main__":
    try: main()
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as e:
        sys.exit(f"UNO setup: {e}")
