"""Exact source-built 0.16 Linux SDK qualification and private cache install.

No stock 0.15 or unqualified QA SDK can be selected by normal UNO Setup.
The publisher's build-input inventory pins this module and release manifest.
"""
import fcntl
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import subprocess
import tempfile
import zipfile

SDK_FAMILY = "0.16.0"
SDK_CMAKE_VERSION = "0.16.0.0"
SDK_CLI_VERSION = "0.16.0.0-dev.unknown"
SDK_RUNTIME_MODULES = (
    "librexapp.so", "librexapu.so", "librexapu-sdl3.so", "librexbase.so",
    "librexfilesystem.so", "librexgpu.so", "librexgpu-xenos-vulkan.so",
    "librexgpu-xenos-null.so", "librexhid.so", "librexhid-sdl3.so",
    "librexkernel.so", "librexppc.so", "librexui.so", "librexui-sdl3.so",
    "librexxam.so", "librexxbdm.so", "libSDL3.so", "libSDL3.so.0",
    "libSDL3.so.0.4.14",
)
HEX = re.compile(r"[0-9a-f]{64}\Z")
def digest(path):
    with Path(path).open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

def clean_path(name):
    return (isinstance(name, str) and len(name) <= 240 and "\\" not in name and ":" not in name
            and not name.startswith("/") and all(x not in ("", ".", "..") for x in name.split("/")))

def read_policy(path, *, qa=False):
    """qa is for an explicitly imported local test fixture; normal Setup never enables it."""
    path = Path(path)
    if path.is_symlink() or not path.is_file() or path.stat().st_size > 1024 * 1024:
        raise RuntimeError("The qualified UNO Linux 0.16 SDK manifest is missing or damaged. Extract the complete release.")
    obj = json.loads(path.read_text(encoding="utf-8"))
    kind = obj.get("kind")
    if kind != "uno-linux-sdk016-release-qualified" and not (qa and kind == "uno-linux-sdk016-private-qa"):
        raise RuntimeError("This Linux SDK is not release-qualified. No old or private SDK will be substituted.")
    if (obj.get("schema") != 1 or obj.get("sdk") != SDK_FAMILY
            or obj.get("cmake") != SDK_CMAKE_VERSION or obj.get("cli") != SDK_CLI_VERSION):
        raise RuntimeError("Incorrect UNO Linux SDK generation or build identity.")
    arc = obj.get("archive", {})
    if (arc.get("name") != "ReXGlue-0.16-Linux-SDK.zip" or not isinstance(arc.get("size"), int)
            or not 1 <= arc["size"] <= 1024**3 or not isinstance(arc.get("sha256"), str)
            or not HEX.fullmatch(arc["sha256"])):
        raise RuntimeError("Invalid exact SDK archive pin.")
    pins = obj.get("files")
    if not isinstance(pins, dict) or not 1 <= len(pins) <= 4096:
        raise RuntimeError("Invalid SDK file inventory.")
    necessary = {"bin/rexglue", "bin/rexglue-COPYING.txt", "bin/rexglue-NOTICE.txt",
                 "lib/cmake/rexglue/rexglueConfig.cmake", "lib/cmake/rexglue/rexglueConfigVersion.cmake",
                 *(f"lib/{n}" for n in SDK_RUNTIME_MODULES)}
    if not necessary <= set(pins) or "lib/libTracyClient.so" in pins:
        raise RuntimeError("The SDK inventory does not contain the coherent non-Tracy 0.16 runtime.")
    if len({n.casefold() for n in pins}) != len(pins):
        raise RuntimeError("The SDK inventory contains colliding paths.")
    for n, row in pins.items():
        if (not clean_path(n) or not isinstance(row, dict)
                or not isinstance(row.get("size"), int) or not 0 <= row["size"] <= 256 * 1024**2
                or not isinstance(row.get("sha256"), str) or not HEX.fullmatch(row["sha256"])):
            raise RuntimeError("Invalid SDK file pin.")
    aliases = [pins[f"lib/{n}"]["sha256"] for n in ("libSDL3.so", "libSDL3.so.0", "libSDL3.so.0.4.14")]
    if len(set(aliases)) != 1:
        raise RuntimeError("SDL library aliases must match the exact compiled runtime.")
    if not isinstance(obj.get("source_receipt_sha256"), str) or not HEX.fullmatch(obj["source_receipt_sha256"]):
        raise RuntimeError("Missing corresponding SDK build receipt digest.")
    return obj

def sdk_tree_error(root, policy, *, run_cli=True, env=None):
    root = Path(root)
    try:
        if root.is_symlink() or not root.is_dir():
            return "SDK root is missing or a symbolic link."
        pins = policy["files"]
        seen = set()
        for p in root.rglob("*"):
            if p.is_symlink():
                return "Unexpected symbolic link in exact SDK inventory."
            if p.is_file():
                name = p.relative_to(root).as_posix()
                row = pins.get(name)
                if row is None or p.stat().st_size != row["size"] or digest(p) != row["sha256"]:
                    return "Unexpected or damaged SDK file: " + name
                seen.add(name)
            elif not p.is_dir():
                return "Non-regular SDK path."
        if seen != set(pins):
            return "SDK file inventory is incomplete."
        if run_cli:
            proc = subprocess.run([str(root/"bin/rexglue"), "--version"], text=True,
                                  capture_output=True, timeout=20, env=env)
            if proc.returncode or proc.stdout.splitlines()[:1] != [policy["cli"]]:
                return "The exact 0.16 compiler tool could not run; check Linux system runtime support."
        return ""
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        return "SDK verification failed: " + str(e)

def extract_exact_sdk(archive, root, policy):
    archive, root = Path(archive), Path(root)
    arc, pins = policy["archive"], policy["files"]
    if (archive.is_symlink() or not archive.is_file() or archive.stat().st_size != arc["size"]
            or digest(archive) != arc["sha256"]):
        raise RuntimeError("The bundled exact ReXGlue 0.16 SDK is missing or damaged; extract the complete release.")
    seen = set()
    with zipfile.ZipFile(archive) as z:
        entries = z.infolist()
        if len(entries) != len(pins):
            raise RuntimeError("Incorrect SDK ZIP inventory.")
        for m in entries:
            full = m.filename
            name = full.removeprefix("linux-amd64/")
            if (not full.startswith("linux-amd64/") or not clean_path(name) or name in seen
                    or name not in pins or m.is_dir() or m.file_size != pins[name]["size"]
                    or not stat.S_ISREG(m.external_attr >> 16)):
                raise RuntimeError("Invalid path, file type or size in SDK ZIP.")
            dest = root / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            with z.open(m) as source, dest.open("xb") as out:
                shutil.copyfileobj(source, out, 256 * 1024)
            if digest(dest) != pins[name]["sha256"]:
                raise RuntimeError("SDK file hash mismatch: " + name)
            dest.chmod(0o755 if name == "bin/rexglue" or ".so" in name else 0o644)
            seen.add(name)
    if seen != set(pins):
        raise RuntimeError("SDK ZIP is incomplete.")

def provision_sdk(archive, cache, policy, *, env=None):
    """Use exact cache or a new repair slot; never delete old data or fall back to .15."""
    cache = Path(cache)
    cache.mkdir(parents=True, exist_ok=True)
    lock = cache/"install.lock"
    fd = os.open(lock, os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW | os.O_NONBLOCK, 0o600)
    with os.fdopen(fd, "rb+") as guard:
        if not stat.S_ISREG(os.fstat(guard.fileno()).st_mode):
            raise RuntimeError("Invalid SDK cache lock.")
        fcntl.flock(guard, fcntl.LOCK_EX)
        sha = policy["archive"]["sha256"]
        for suffix in ("", "-repair-1", "-repair-2"):
            destination = cache/(sha+suffix)
            if destination.exists() or destination.is_symlink():
                if not destination.is_symlink() and not sdk_tree_error(destination, policy, env=env):
                    return destination
                continue
            with tempfile.TemporaryDirectory(prefix=".sdk016-", dir=cache) as tmp:
                stage = Path(tmp)/"linux-amd64"
                stage.mkdir()
                extract_exact_sdk(archive, stage, policy)
                problem = sdk_tree_error(stage, policy, env=env)
                if problem:
                    raise RuntimeError(problem)
                stage.rename(destination)
                return destination
        raise RuntimeError("Three SDK cache repair slots are occupied; move the damaged caches aside and retry.")

def runtime_pins(policy):
    return {name: policy["files"]["lib/"+name]["sha256"] for name in SDK_RUNTIME_MODULES}

def verify_runtime(target, policy):
    target = Path(target)
    for name, expected in runtime_pins(policy).items():
        f = target/name
        if f.is_symlink() or not f.is_file() or digest(f) != expected:
            raise RuntimeError("UNO 0.16 runtime missing or damaged: "+name)
    if (target/"libTracyClient.so").exists():
        raise RuntimeError("Unexpected legacy Tracy module in UNO 0.16 runtime.")
