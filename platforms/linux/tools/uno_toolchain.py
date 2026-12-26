"""Discover compatible Linux tools or install pinned upstream files in the user's cache."""
import concurrent.futures
import contextlib
import fcntl
import hashlib
import hmac
import io
import json
import os
import posixpath
import re
import shutil
import stat
import subprocess
import tarfile
import tempfile
import time
import zipfile
from dataclasses import dataclass
from pathlib import Path, PurePosixPath
from urllib.parse import urlsplit
from urllib.request import Request, build_opener
from uno_linux_update import ASSET_HOSTS, RestrictRedirects

HERE = Path(__file__).resolve().parent
CACHE = Path.home() / ".cache/uno-recomp/dependencies"
DEBIAN = "https://deb.debian.org/debian/"
SNAPSHOT = "https://snapshot.debian.org/archive/debian/20261215T000000Z/"
HOSTS = ASSET_HOSTS | {"api.github.com", "deb.debian.org", "snapshot.debian.org"}
PINNED = {
    "cmake": ("https://github.com/Kitware/CMake/releases/download/v4.5.1/cmake-4.5.1-linux-x86_64.tar.gz",
              67009694, "83b71181fb62b4fe8f26067a9321448572e7a43bd04ff6c7f54a24c33698f16d"),
    "ninja": ("https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-linux.zip",
              134040, "5749cbc4e668273514150a80e387a957f933c6ed3f5f11e03fb30955e2bbead6"),
    "sdk": ("https://github.com/rexglue/rexglue-sdk/releases/download/v0.10.0/rexglue-sdk-0.10.0-linux-amd64.zip",
            121616313, "0388edb3f8fb1444f1b0ad5d440cb02d9690ac20a76b04fd6b7dcc19f59328a6"),
}
API = {
    "cmake": "https://api.github.com/repos/Kitware/CMake/releases/assets/768368919",
    "ninja": "https://api.github.com/repos/ninja-build/ninja/releases/assets/318865358",
    "sdk": "https://api.github.com/repos/rexglue/rexglue-sdk/releases/assets/524339853",
}
SDK_FILES = {
    "bin/rexglue": "a5bed3c632f444d336c648b75020a7ffd7c580e4356a5ec0046e6906ecfbba05",
    "lib/librexruntime.so": "d8fb56afa03ce924394691685f51a3e5233a2cc542f4c903341ad8937ab81ffb",
    "lib/cmake/rexglue/rexglueConfig.cmake": "24248d80ec90e45569f45eefab93ff25f6eced2f2bb3ba7d9cb83b1a104a28da",
}

@dataclass(frozen=True)
class Pin:
    urls: tuple[str, ...]
    size: int
    sha: str

def hash_file(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

@contextlib.contextmanager
def lock(path):
    path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    fd = os.open(path, os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_NONBLOCK, 0o600)
    with os.fdopen(fd, "rb+") as guard:
        if not stat.S_ISREG(os.fstat(fd).st_mode):
            raise RuntimeError("A Linux dependency cache lock is not a regular file.")
        fcntl.flock(guard, fcntl.LOCK_EX)
        yield

def fetch(pin, out):
    headers = {"User-Agent":"UNO-Recomp-Linux/1.6.3","Accept":"application/octet-stream"}
    opener = build_opener(RestrictRedirects(HOSTS))
    failures = []
    for url in pin.urls:
        origin = urlsplit(url)
        if (origin.scheme!="https" or origin.hostname not in HOSTS or origin.username or origin.password
                or origin.port not in (None,443)):
            raise RuntimeError("An unapproved Linux tool download URL was rejected.")
        actual = hashlib.sha256()
        n = 0
        deadline = time.monotonic()+360
        try:
            with opener.open(Request(url, headers=headers),timeout=25) as data, out.open("xb") as dest:
                while chunk := data.read(256*1024):
                    n+=len(chunk)
                    if n>pin.size or time.monotonic()>deadline:
                        raise ValueError("download exceeded its size or time limit")
                    actual.update(chunk)
                    dest.write(chunk)
            if n != pin.size or not hmac.compare_digest(actual.hexdigest(),pin.sha):
                raise ValueError("download did not match its pinned size and SHA-256")
            return
        except (OSError, ValueError) as e:
            failures.append(f"{origin.hostname}: {e}")
            out.unlink(missing_ok=True)
    raise RuntimeError("Could not get a verified Linux dependency. Check your Internet connection and try again. "
                       + " / ".join(failures))

def bounded_tar(archive, root, *, deb=False):
    total=0
    for n,m in enumerate(archive,1):
        if n>160_000 or m.issparse() or not (m.isdir() or m.isfile() or m.issym() or m.islnk()):
            raise ValueError("Invalid Linux tool archive entry.")
        total+=m.size
        if m.size<0 or total>3*1024**3:
            raise ValueError("Linux tool archive exceeded its unpacked size limit.")
        name=m.name.removeprefix("./")
        if name in ("",".") and m.isdir():
            continue
        path=PurePosixPath(name)
        if path.is_absolute() or ".." in path.parts or "\\" in name:
            raise ValueError("Invalid path in Linux tool archive.")
        if deb and m.issym() and m.linkname.startswith("/"):
            m.linkname=posixpath.relpath(m.linkname.lstrip("/"),start=str(path.parent))
        filtered=tarfile.data_filter(m,root)
        if filtered is not None:
            # Python 3.11 and 3.12 support the same security filter, but
            # filtering manually above also permits rebasing Debian links.
            archive.extract(filtered,root,set_attrs=True,numeric_owner=False,filter="data")

def bounded_zip(path, root):
    total=0
    seen=set()
    with zipfile.ZipFile(path) as z:
        for n,m in enumerate(z.infolist(),1):
            s=m.filename.rstrip("/")
            p=PurePosixPath(s)
            mode=m.external_attr>>16
            total+=m.file_size
            if (n>20_000 or total>1024**3 or not p.parts or p.is_absolute() or s in seen
                or any(x in ("",".","..") for x in s.split("/")) or "\\" in s or ":" in s
                or (stat.S_IFMT(mode) and not (stat.S_ISREG(mode) or stat.S_ISDIR(mode)))):
                raise ValueError("Invalid Linux tool ZIP entry.")
            seen.add(s)
            dest=root.joinpath(*p.parts)
            if m.is_dir():
                dest.mkdir(parents=True,exist_ok=True)
            else:
                dest.parent.mkdir(parents=True,exist_ok=True)
                with z.open(m) as src, dest.open("xb") as out:
                    shutil.copyfileobj(src,out,256*1024)
                dest.chmod(0o755 if mode&0o111 else 0o644)

def unpack_deb(path, root):
    with path.open("rb") as f:
        if f.read(8)!=b"!<arch>\n":
            raise ValueError("Invalid Debian tool archive.")
        while h:=f.read(60):
            if len(h)!=60 or h[-2:]!=b"`\n":
                raise ValueError("Invalid Debian archive member.")
            n=int(h[48:58])
            if not 0<=n<=path.stat().st_size-f.tell():
                raise ValueError("Invalid Debian archive member size.")
            if h[:16].strip().rstrip(b"/")==b"data.tar.xz":
                with tarfile.open(fileobj=io.BytesIO(f.read(n)),mode="r:xz") as t:
                    bounded_tar(t,root,deb=True)
                return
            f.seek(n+(n%2),1)
    raise ValueError("Debian tool package did not contain pinned xz data.")

def checked_output(argv):
    try:
        return subprocess.run(argv,check=True,capture_output=True,text=True,timeout=20).stdout
    except (subprocess.SubprocessError,OSError):
        return ""

def simple_ok(path,name):
    floor={"cmake":(3,25),"ninja":(1,10)}[name]
    out=checked_output([str(path),"--version"])
    pattern=r"cmake version (\d+)\.(\d+)" if name=="cmake" else r"^\s*(\d+)\.(\d+)"
    match=re.search(pattern,out)
    return bool(match and tuple(map(int,match.groups()))>=floor)

def sdk_ok(path):
    try:
        return all((path/n).is_file() and not (path/n).is_symlink() and hash_file(path/n)==h
                   for n,h in SDK_FILES.items()) and bool(checked_output([str(path/"bin/rexglue"),"--version"]))
    except OSError:
        return False

def component(name, inspect, candidates):
    for x in candidates:
        if x and inspect(Path(x)):
            print(f"Using installed {name}: {x}",flush=True)
            return Path(x)
    url,size,sha=PINNED[name]
    suffix={"cmake":"cmake-4.5.1-linux-x86_64/bin/cmake","ninja":"ninja","sdk":"linux-amd64"}[name]
    home=CACHE/name
    dest=home/sha
    with lock(home/"install.lock"):
        p=dest/suffix
        if not dest.is_symlink() and (dest/"receipt.sha256").is_file() and (dest/"receipt.sha256").read_text().strip()==sha and inspect(p):
            print(f"Reusing cached {name}.",flush=True)
            return p
        if dest.exists() or dest.is_symlink():
            raise RuntimeError(f"Incomplete {name} cache left untouched: {dest}. Move it aside and try again.")
        print(f"Downloading {name} ({(size+999999)//1000000} MB) from its publisher. No system changes.",flush=True)
        with tempfile.TemporaryDirectory(prefix=".fetch-",dir=home) as t:
            tmp=Path(t)
            archive=tmp/"download"
            fetch(Pin((url,API[name]),size,sha),archive)
            root=tmp/"install"; root.mkdir()
            if name=="cmake":
                with tarfile.open(archive,"r:gz") as t:
                    bounded_tar(t,root)
            else:
                bounded_zip(archive,root)
                (root/("ninja" if name=="ninja" else "linux-amd64/bin/rexglue")).chmod(0o755)
            if not inspect(root/suffix):
                raise RuntimeError(f"The downloaded {name} could not run on this Linux system.")
            (root/"receipt.sha256").write_text(sha+"\n")
            root.rename(dest)
    return p

def compiler_ok(cc,cxx):
    mv=r"(?:clang version)\s+(\d+)\."
    a=re.search(mv,checked_output([str(cc),"--version"]))
    b=re.search(mv,checked_output([str(cxx),"--version"]))
    if not (a and b and a[1]==b[1] and int(a[1])>=19):
        return False
    try:
        with tempfile.TemporaryDirectory(prefix="uno-clang-probe-") as t:
            t=Path(t)
            (t/"probe.c").write_text("#include <stdint.h>\nint main(void){return sizeof(uint64_t)!=8;}\n")
            (t/"probe.cpp").write_text(
                "#include <format>\n#include <expected>\n#ifndef __GLIBCXX__\n#error Need libstdc++\n#endif\n"
                "int main(){std::expected<int,int> v=42;return std::format(\"{}\",*v)!=\"42\";}\n")
            for exe,path,args in ((cc,"probe.c",[]),(cxx,"probe.cpp",["-std=c++23"])):
                subprocess.run([str(exe),*args,str(t/path),"-o",str(t/"probe")],check=True,timeout=30,
                               stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
                subprocess.run([str(t/"probe")],check=True,timeout=15,
                               stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        return True
    except (subprocess.SubprocessError,OSError):
        return False

def native_compiler():
    requested=(os.getenv("CC"),os.getenv("CXX"))
    if all(requested):
        yield tuple(shutil.which(x) for x in requested)
    yield (shutil.which("clang"),shutil.which("clang++"))
    for v in range(25,18,-1):
        yield (shutil.which(f"clang-{v}"),shutil.which(f"clang++-{v}"))

def compiler():
    override=os.environ.get("UNO_LINUX_TOOLCHAIN")
    if override:
        root=Path(override).expanduser().absolute()/"bin"
        if compiler_ok(root/"clang", root/"clang++"):
            return root/"clang",root/"clang++"
        raise RuntimeError("UNO_LINUX_TOOLCHAIN does not provide a working Clang 19+ C/C++23 toolchain.")
    seen=set()
    for cc,cxx in native_compiler():
        if cc and cxx and (cc,cxx) not in seen:
            seen.add((cc,cxx))
            if compiler_ok(cc,cxx):
                print(f"Using installed compiler: {cxx}",flush=True)
                return Path(cc),Path(cxx)
    reference=HERE/"linux-toolchain"
    # Include the matching wrapper scripts in the cache identity.
    lockfile=reference/"debian-lock.json"
    sha=hashlib.sha256(b"uno-clang-cache-layout-v1\0"+b"".join((reference/n).read_bytes() for n in
                               ("debian-lock.json","clang","ld.lld","llvm-ar"))).hexdigest()
    home=CACHE/"clang"
    dest=home/sha
    cc,cxx=dest/"bin/clang",dest/"bin/clang++"
    with lock(home/"install.lock"):
        if not dest.is_symlink() and (dest/"receipt.sha256").is_file() and (dest/"receipt.sha256").read_text().strip()==sha and compiler_ok(cc,cxx):
            print("Reusing cached Clang and its build libraries.",flush=True)
            return cc,cxx
        if dest.exists() or dest.is_symlink():
            raise RuntimeError(f"Incomplete Clang cache left untouched: {dest}. Move it aside and try again.")
        packages=json.loads(lockfile.read_text())
        size=sum(i["Size"] for i in packages.values())
        print(f"Downloading Clang 19 and its build libraries from Debian ({(size+999999)//1000000} MB). No system changes.",flush=True)
        with tempfile.TemporaryDirectory(prefix=".fetch-",dir=home) as folder:
            t=Path(folder)
            def package(item):
                n,m=item
                path=t/(n+".deb")
                fetch(Pin((DEBIAN+m["Filename"],SNAPSHOT+m["Filename"]),m["Size"],m["SHA256"]),path)
                return path
            with concurrent.futures.ThreadPoolExecutor(max_workers=5) as pool:
                downloaded=list(pool.map(package,sorted(packages.items())))
            root=t/"install"; root.mkdir()
            for path in downloaded:
                unpack_deb(path,root)
            for name in ("lib", "lib64"):
                if not (root/name).exists(): (root/name).symlink_to("usr/"+name)
            # Debian tools can have optional dangling instrumentation links;
            # any retained links must still stay inside this sysroot.
            for p in root.rglob("*"):
                if p.is_symlink():
                    target=p.resolve(strict=False)
                    if not target.is_relative_to(root):
                        raise RuntimeError("A compiler symlink escapes the dependency cache.")
                    if not p.exists():
                        p.unlink()
            b=root/"bin"; b.mkdir(exist_ok=True)
            for n in ("clang","ld.lld","llvm-ar"):
                shutil.copyfile(reference/n,b/n); (b/n).chmod(0o755)
            (b/"clang++").symlink_to("clang")
            (b/"llvm-ranlib").symlink_to("llvm-ar")
            if not compiler_ok(b/"clang",b/"clang++"):
                raise RuntimeError("The downloaded Clang could not compile and run a local C++23 test.")
            (root/"receipt.sha256").write_text(sha+"\n")
            root.rename(dest)
    return cc,cxx

def tools():
    cc,cxx=compiler()
    override=os.getenv("UNO_LINUX_TOOLCHAIN")
    prefix=Path(override).expanduser()/"bin" if override else None
    def find(name):
        return str(component(name,lambda p:simple_ok(p,name),
                   [prefix/name if prefix else None,shutil.which(name)]))
    return str(cxx),str(cc),find("cmake"),find("ninja")

def sdk(existing):
    override=os.getenv("UNO_REXSDK")
    if override:
        path=Path(override).expanduser().resolve()
        if not sdk_ok(path):
            raise RuntimeError("UNO_REXSDK does not point to the verified stock ReXGlue 0.10.0 Linux SDK.")
        return path
    choices=[existing/"sdk-v0.10.0-x86_64/linux-amd64"]
    choices.extend(Path(p).expanduser() for p in os.getenv("CMAKE_PREFIX_PATH","").split(os.pathsep) if p)
    choices.extend([Path.home()/".local",Path("/usr/local"),Path("/opt/rexglue/linux-amd64")])
    return component("sdk",sdk_ok,choices)
