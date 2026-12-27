#!/usr/bin/env python3
"""Standalone UNO updater. Never used when RecompLauncher owns the install."""
from __future__ import annotations

import argparse
import ast
import fcntl
import hashlib
import hmac
import json
import os
import re
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile
from pathlib import Path, PurePosixPath
from urllib.error import URLError
from urllib.parse import urlsplit
from urllib.request import HTTPRedirectHandler, Request, build_opener

REPO = "BlashtedPC/Uno-2006-Xbox-360-Recompilation"
LATEST = f"https://api.github.com/repos/{REPO}/releases/latest"
MAX_DOWNLOAD = 2 * 1024**3 - 1
MAX_UNPACKED = 4 * 1024**3
MAX_FILES = 20000
HEADERS = {"Accept": "application/vnd.github+json", "User-Agent": "UNO-Recomp-Standalone"}
TAG = re.compile(r"v(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\Z")
SAFE_COMPONENT = re.compile(r"[^\\/:\x00-\x1f]{1,180}\Z")
ASSET_HOSTS = {"github.com", "release-assets.githubusercontent.com", "objects.githubusercontent.com"}

def version(tag):
    match=TAG.fullmatch(tag) if isinstance(tag,str) else None
    return tuple(map(int,match.groups())) if match else ()

def owned_by_launcher():
    return os.environ.get("RECOMPLAUNCHER")=="1" or bool(os.environ.get("RECOMPLAUNCHER_DATA"))

def select(release,current):
    if release.get("draft") is not False or release.get("prerelease") is not False:
        return None
    tag=release.get("tag_name")
    offered=version(tag)
    if not offered or offered<=version("v"+current):
        return None
    for suffix in ("tar.gz","zip"):
        name=f"UnoRecomp-{tag}-Linux-x64.{suffix}"
        found=[a for a in release.get("assets",[]) if isinstance(a,dict)
               and a.get("name")==name and a.get("state")=="uploaded"]
        if found:
            break
    if not found:
        return None
    if len(found)!=1:
        raise ValueError("The Linux tools asset is ambiguous.")
    url=f"https://github.com/{REPO}/releases/download/{tag}/{name}"
    asset=found[0]
    size=asset.get("size")
    digest=asset.get("digest")
    if (asset.get("browser_download_url")!=url or type(size) is not int or not 0<size<=MAX_DOWNLOAD
            or not isinstance(digest,str) or not re.fullmatch(r"sha256:[0-9a-f]{64}",digest)):
        raise ValueError("GitHub did not supply the expected Linux release URL, size and SHA-256.")
    return tag,url,size,digest.removeprefix("sha256:")

class RestrictRedirects(HTTPRedirectHandler):
    def __init__(self, hosts):
        self.hosts=hosts
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        target=urlsplit(newurl)
        if (target.scheme!="https" or target.hostname not in self.hosts
                or target.username or target.password or target.port not in (None,443)):
            raise ValueError("The Linux update was redirected outside GitHub.")
        return super().redirect_request(req,fp,code,msg,headers,newurl)

def fetch_release():
    with build_opener(RestrictRedirects({"api.github.com"})).open(Request(LATEST,headers=HEADERS),timeout=10) as f:
        raw=f.read(1024*1024+1)
    if len(raw)>1024*1024:
        raise ValueError("The GitHub release record was too large.")
    return json.loads(raw)

def fetch_archive(url, size, sha, archive):
    seen=0
    hasher=hashlib.sha256()
    deadline=time.monotonic()+120
    header={"Accept":"application/octet-stream","User-Agent":HEADERS["User-Agent"]}
    with build_opener(RestrictRedirects(ASSET_HOSTS)).open(Request(url,headers=header),timeout=12) as src, archive.open("xb") as dst:
        while chunk:=src.read(128*1024):
            seen+=len(chunk)
            if seen>size or time.monotonic()>deadline:
                raise ValueError("The Linux release exceeded its verified size or transfer deadline.")
            hasher.update(chunk)
            dst.write(chunk)
    if seen!=size or not hmac.compare_digest(hasher.hexdigest(),sha):
        raise ValueError("The Linux archive did not match the GitHub release checksum.")

def safe_member(entry):
    raw=entry.name.rstrip("/")
    if raw in (".","") and entry.isdir():
        return None
    raw=raw.removeprefix("./")
    parts=raw.split("/")
    if (len(parts)>20 or not parts or any(not SAFE_COMPONENT.fullmatch(x) or x in (".","..") for x in parts)
            or not (entry.isdir() or entry.isfile())
            or (entry.isfile() and entry.type not in (tarfile.REGTYPE,tarfile.AREGTYPE)) or entry.issparse()):
        raise ValueError("The Linux tools archive contains an invalid path, special file or link.")
    low=[p.casefold() for p in parts]
    if ("recompdata" in low or "uno_2006" in low or "uno_2006.exe" in low
            or any(p.endswith((".xex",".xexp",".xzp",".iso",".o",".obj",".pdb",".pyc")) for p in low)
            or any(low[i:i+2]==["generated","default"] for i in range(len(low)-1))):
        raise ValueError("The Linux update is not a tools-only archive.")
    return PurePosixPath(*parts)

def source_entries(archive):
    if archive.suffix==".zip":
        with zipfile.ZipFile(archive) as file:
            for info in file.infolist():
                mode=info.external_attr>>16
                kind=stat.S_IFMT(mode)
                if info.flag_bits&1 or (info.is_dir() and kind not in (0,stat.S_IFDIR)) or (
                    not info.is_dir() and kind not in (0,stat.S_IFREG)):
                    raise ValueError("Unexpected ZIP member type in the Linux tools.")
                entry=tarfile.TarInfo(info.filename)
                entry.type=tarfile.DIRTYPE if info.is_dir() else tarfile.REGTYPE
                entry.mode=mode
                entry.size=info.file_size
                yield entry, lambda: file.open(info)
    else:
        with tarfile.open(archive,"r|gz") as file:
            for entry in file:
                yield entry, lambda: file.extractfile(entry)

def extract(archive,destination,tag):
    destination.mkdir()
    seen=set()
    total=0
    from contextlib import closing
    with closing(source_entries(archive)) as entries:
        for i,(entry,open_member) in enumerate(entries,1):
            if i>MAX_FILES or entry.size<0:
                raise ValueError("The Linux tools archive exceeds its file limits.")
            rel=safe_member(entry)
            if rel is None:
                continue
            key=rel.as_posix().casefold()
            if key in seen:
                raise ValueError("The Linux tools archive contains duplicate paths.")
            seen.add(key)
            out=destination.joinpath(*rel.parts)
            if entry.isdir():
                out.mkdir(parents=True,exist_ok=True)
                continue
            total+=entry.size
            if total>MAX_UNPACKED:
                raise ValueError("The expanded Linux tools archive is too large.")
            src=open_member()
            if src is None:
                raise ValueError("Could not read one of the Linux tools.")
            out.parent.mkdir(parents=True,exist_ok=True)
            with src, out.open("xb") as f:
                remaining=entry.size
                while remaining:
                    buf=src.read(min(128*1024,remaining))
                    if not buf:
                        raise ValueError("The Linux tools archive was truncated.")
                    remaining-=len(buf)
                    f.write(buf)
                os.fchmod(f.fileno(),0o755 if entry.mode & 0o111 else 0o644)
    entries=list(destination.iterdir())
    bundle=entries[0] if len(entries)==1 and entries[0].is_dir() else destination
    return bundle if verify_bundle(bundle,tag) else None

def installed_revision(bundle):
    init=bundle/"tools/uno_linux.py"
    with init.open("rb") as f:
        src=f.read(128*1024+1)
    if len(src)>128*1024:
        return None
    tree=ast.parse(src)
    values = {k:[] for k in ("VERSION","INSTALL_REVISION")}
    for item in tree.body:
        if (isinstance(item,ast.Assign) and len(item.targets)==1
                and isinstance(item.targets[0],ast.Name)
                and item.targets[0].id in values
                and isinstance(item.value,ast.Constant)
                and isinstance(item.value.value,str)):
            values[item.targets[0].id].append(item.value.value)
    if any(len(v)!=1 for v in values.values()):
        return None
    ver=values["VERSION"][0]
    rev=values["INSTALL_REVISION"][0]
    if not version("v"+ver) or not re.fullmatch(re.escape(ver)+r"-x86_64-(?:sdk01[56]-)?r[1-9][0-9]{0,5}",rev):
        return None
    return ver,rev

def prepared_ok(tools,tag,root):
    info=installed_revision(tools)
    if not info or info[0]!=tag.removeprefix("v"):
        return False
    path=root.parent/"builds"/"Linux"/info[1]
    if not path.is_dir() or path.is_symlink():
        return False
    if "-sdk015-" not in info[1] and "-sdk016-" not in info[1]:
        # Preserve the original standalone 1.x readiness shape.
        return all((path/p).is_file() for p in ("install-ready.txt","game/default.xex","update/default.xexp",
                                                "bin/uno_2006","bin/librexruntime.so","bin/librexgpu-xenos.so"))
    # ReXGlue 0.15 and 0.16 ship modular runtime files, not the legacy monolith.
    # Verify the exact readiness markers and receipt generated by the 2.0 setup.
    def regular(rel):
        file=path/rel
        return not file.is_symlink() and not file.parent.is_symlink() and file.is_file() and file.stat().st_size>0
    marker=path/"install-ready.txt"
    if not regular("install-ready.txt") or marker.stat().st_size>256 or marker.read_text().strip()!=info[1]:
        return False
    inputs=tools/"tools/build-inputs.json"
    if inputs.is_symlink() or not inputs.is_file() or inputs.stat().st_size>1024*1024:
        return False
    identity=hashlib.sha256(inputs.read_bytes()).hexdigest()
    bundle_name="bundle-"+identity+".ready"
    if not regular(bundle_name) or (path/bundle_name).stat().st_size>80 or (path/bundle_name).read_text(encoding="ascii").strip()!=identity:
        return False
    required={"bin/uno_2006_tu5","game/default.xex","game/default.xexp","game/Uno.xzp",
              "update/default.xexp","update/Uno.xzp","bin/libuno-vr.so"}
    if "-sdk016-" in info[1]:
        from uno_sdk016_linux import SDK_RUNTIME_MODULES, read_policy, verify_runtime
        try:
            policy=read_policy(tools/"tools/sdk016/manifest.json")
            verify_runtime(path/"bin",policy)
        except (OSError,ValueError,RuntimeError):
            return False
        required.update("bin/"+n for n in SDK_RUNTIME_MODULES)
    else:
        required.update("bin/"+n for n in (
            "librexapp.so","librexapu.so","librexapu-sdl3.so","librexbase.so","librexfilesystem.so",
            "librexgpu.so","librexgpu-xenos-vulkan.so","librexgpu-xenos-null.so","librexhid.so",
            "librexhid-sdl3.so","librexkernel.so","librexppc.so","librexui.so","librexui-sdl3.so",
            "librexxam.so","librexxbdm.so","libSDL3.so","libSDL3.so.0","libSDL3.so.0.4.14","libTracyClient.so"))
    optional={"bin/libuno_discord_provider.so","bin/libdiscord_partner_sdk.so"}
    if (tools/"port/discord-runtime/application-id.txt").is_file():
        required.update(optional)
    receipt=path/"install-integrity.sha256"
    if not regular("install-integrity.sha256") or receipt.stat().st_size>32768:
        return False
    seen=set()
    for row in receipt.read_text(encoding="ascii").splitlines():
        fields=row.split()
        if len(fields)!=3 or not re.fullmatch(r"[0-9a-f]{64}",fields[0]) or not re.fullmatch(r"[1-9][0-9]{0,19}",fields[1]):
            return False
        expected,size,name=fields
        if name not in required|optional or name in seen or not regular(name) or (path/name).stat().st_size!=int(size):
            return False
        # A same-size corrupt file must not cause auto-update to activate a broken title.
        with (path/name).open("rb") as content:
            if hashlib.file_digest(content,"sha256").hexdigest()!=expected:
                return False
        seen.add(name)
    return required<=seen and len(seen&optional) in (0,len(optional))
 
def verify_bundle(bundle,tag):
    manifest=bundle/"recomplauncher.json"
    if not all((bundle/name).is_file() and not (bundle/name).is_symlink() for name in ("Start UNO.sh","UNO Settings.sh")):
        return False
    info=installed_revision(bundle)
    if not info or info[0]!=tag.removeprefix("v") or manifest.stat().st_size>1024*1024:
        return False
    if "-sdk016-" in info[1]:
        from uno_sdk016_linux import read_policy, digest
        try:
            policy=read_policy(bundle/"tools/sdk016/manifest.json")
            sdk=bundle/"tools/sdk016"/policy["archive"]["name"]
            if sdk.is_symlink() or not sdk.is_file() or sdk.stat().st_size!=policy["archive"]["size"] or digest(sdk)!=policy["archive"]["sha256"]:
                return False
        except (OSError,ValueError,RuntimeError):
            return False
    data=json.loads(manifest.read_text(encoding="utf-8-sig"))
    return data.get("repo")==REPO and data.get("format")==1 and data.get("start",{}).get("program")==["Start UNO.sh"]

def latest_installed(root,current):
    if owned_by_launcher() or not root.is_dir():
        return None
    choices=[]
    for item in root.iterdir():
        v=version(item.name)
        if (v and v>version("v"+current) and not item.is_symlink()
                and (item/"verified-tools.txt").is_file()):
            tools=item/"tools"
            try:
                if not tools.is_symlink() and verify_bundle(tools,item.name) and prepared_ok(tools,item.name,root):
                    choices.append((v,tools))
            except (OSError,ValueError,SyntaxError,AttributeError):
                continue
    return max(choices, default=((),None))[1]

def update(root,prepared,current):
    if owned_by_launcher() or os.geteuid()==0:
        return
    root.mkdir(parents=True,exist_ok=True)
    fd=os.open(root/"update.lock",os.O_CREAT|os.O_RDWR|os.O_CLOEXEC|os.O_NOFOLLOW|os.O_NONBLOCK,0o600)
    with os.fdopen(fd,"rb+") as lock:
        if not stat.S_ISREG(os.fstat(lock.fileno()).st_mode):
            raise ValueError("The update lock is not a regular file.")
        try:
            fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        except BlockingIOError:
            return
        stamp=root/"last-attempt"
        now=time.time()
        if stamp.exists() and 0<=now-stamp.stat().st_mtime<86400:
            return
        stamp.touch()
        log=root/"update.log"
        with log.open("w",encoding="utf-8") as status:
            def note(msg):
                print(msg,file=status,flush=True)
            try:
                match=select(fetch_release(),current)
                if not match:
                    note("No newer stable Linux tools package.")
                    return
                tag,url,size,sha=match
                final=root/tag
                if final.exists() or final.is_symlink():
                    return
                with tempfile.TemporaryDirectory(prefix=".pending-",dir=root) as tmp:
                    staging=Path(tmp)
                    archive=staging/("tools.zip" if url.endswith(".zip") else "tools.tar.gz")
                    note(f"Verifying the GitHub download for {tag}.")
                    fetch_archive(url,size,sha,archive)
                    extracted=extract(archive,staging/"unpacked",tag)
                    if not extracted:
                        raise ValueError("The downloaded Linux tools or manifest did not match the release.")
                    install=staging/"install"
                    install.mkdir()
                    extracted.rename(install/"tools")
                    note(f"Building {tag} locally from the already prepared player files.")
                    subprocess.run([sys.executable,install/"tools/tools/uno_linux.py","setup",
                                    "--game",prepared/"game","--tu5",prepared/"update"],stdout=status,stderr=status,
                                   timeout=2700,check=True)
                    if not prepared_ok(install/"tools",tag,root):
                        raise ValueError("The updated tools did not leave a complete local build.")
                    (install/"verified-tools.txt").write_text(sha+"\n")
                    install.rename(final)
                    note(f"{tag} is ready for the next standalone launch.")
            except (OSError,ValueError,SyntaxError,AttributeError,URLError,tarfile.TarError,zipfile.BadZipFile,subprocess.SubprocessError) as e:
                note(f"Kept the current build: {e}")

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--root",type=Path,required=True)
    p.add_argument("--prepared",type=Path,required=True)
    p.add_argument("--current",required=True)
    a=p.parse_args()
    if not a.root.is_absolute() or not a.prepared.is_absolute() or not version("v"+a.current):
        p.error("Invalid standalone update path or version.")
    update(a.root,a.prepared,a.current)

if __name__=="__main__":
    main()
