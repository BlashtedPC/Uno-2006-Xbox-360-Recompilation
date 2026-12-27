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
from uno_setup_diagnostics import clean_launcher_env
from uno_sdk016_linux import read_policy, sdk_tree_error, provision_sdk

HERE = Path(__file__).resolve().parent
CACHE = Path.home() / ".cache/uno-recomp/dependencies"
DEBIAN = "https://deb.debian.org/debian/"
SNAPSHOT = "https://snapshot.debian.org/archive/debian/20261215T000000Z/"
HOSTS = ASSET_HOSTS | {"api.github.com", "deb.debian.org", "snapshot.debian.org", "apt.llvm.org"}
PINNED = {
    "cmake": ("https://github.com/Kitware/CMake/releases/download/v4.5.1/cmake-4.5.1-linux-x86_64.tar.gz",
              67009694, "83b71181fb62b4fe8f26067a9321448572e7a43bd04ff6c7f54a24c33698f16d"),
    "ninja": ("https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-linux.zip",
              134040, "5749cbc4e668273514150a80e387a957f933c6ed3f5f11e03fb30955e2bbead6"),

}
API = {
    "cmake": "https://api.github.com/repos/Kitware/CMake/releases/assets/768368919",
    "ninja": "https://api.github.com/repos/ninja-build/ninja/releases/assets/318865358",

}
SDK016_ROOT = HERE / "sdk016"
TOOLCHAIN016_LOCK = HERE / "linux-toolchain/sdk016-toolchain-lock.json"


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
    headers = {"User-Agent":"UNO-Recomp-Linux/2.0.0","Accept":"application/octet-stream"}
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
            member=h[:16].strip().rstrip(b"/")
            if member in (b"data.tar.xz",b"data.tar.gz"):
                with tarfile.open(fileobj=io.BytesIO(f.read(n)),mode="r:*") as t:
                    bounded_tar(t,root,deb=True)
                return
            if member==b"data.tar.zst":
                zstd=shutil.which("zstd")
                if not zstd:raise RuntimeError("Installing the matching GNU 14 headers requires zstd; install zstd or GNU 14 development files.")
                with tempfile.TemporaryFile() as compressed:
                    compressed.write(f.read(n));compressed.seek(0)
                    proc=subprocess.Popen([zstd,"-q","-d","-c"],stdin=compressed,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
                    try:
                        data=proc.stdout.read(256*1024*1024+1)
                        if len(data)>256*1024*1024:raise ValueError("GCC package exceeds unpack limit.")
                        if proc.wait(timeout=60):raise ValueError("Could not decompress GCC package.")
                    finally:
                        if proc.poll() is None:proc.kill();proc.wait()
                    with tarfile.open(fileobj=io.BytesIO(data),mode="r:") as t:bounded_tar(t,root,deb=True)
                return
            f.seek(n+(n%2),1)
    raise ValueError("Debian tool package did not contain supported pinned data.")

def checked_output(argv):
    try:
        return subprocess.run(argv,check=True,capture_output=True,text=True,timeout=20,env=clean_launcher_env()).stdout
    except (subprocess.SubprocessError,OSError):
        return ""

def simple_ok(path,name):
    floor={"cmake":(3,25),"ninja":(1,10)}[name]
    out=checked_output([str(path),"--version"])
    pattern=r"cmake version (\d+)\.(\d+)" if name=="cmake" else r"^\s*(\d+)\.(\d+)"
    match=re.search(pattern,out)
    return bool(match and tuple(map(int,match.groups()))>=floor)

def sdk_ok(path, policy):
    return not sdk_tree_error(path, policy, env=clean_launcher_env())

def repairable_cache(home, sha, valid):
    """Use a verified cache or a fresh bounded repair slot. Never remove old trees."""
    for suffix in ("", "-repair-1", "-repair-2"):
        dest=home/(sha+suffix)
        if not dest.is_symlink() and (dest/"receipt.sha256").is_file():
            try:
                if (dest/"receipt.sha256").read_text().strip()==sha and valid(dest):
                    return dest, True
            except (OSError, ValueError):
                pass
        if not dest.exists() and not dest.is_symlink():
            if suffix: print(f"Repairing an incomplete dependency cache in a separate folder: {dest}",flush=True)
            return dest, False
    raise RuntimeError(f"Three incomplete dependency cache folders remain untouched in {home}. Move them aside and retry.")

def component(name, inspect, candidates):
    for x in candidates:
        if x and inspect(Path(x)):
            print(f"Using installed {name}: {x}",flush=True)
            return Path(x)
    url,size,sha=PINNED[name]
    suffix={"cmake":"cmake-4.5.1-linux-x86_64/bin/cmake","ninja":"ninja"}[name]
    home=CACHE/name
    with lock(home/"install.lock"):
        dest, cached=repairable_cache(home,sha,lambda d:inspect(d/suffix))
        p=dest/suffix
        if cached:
            print(f"Reusing cached {name}.",flush=True)
            return p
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
                (root/"ninja").chmod(0o755)
            if not inspect(root/suffix):
                raise RuntimeError(f"The downloaded {name} could not run on this Linux system.")
            (root/"receipt.sha256").write_text(sha+"\n")
            root.rename(dest)
    return p

def compiler_ok(cc,cxx):
    mv=r"(?:clang version)\s+(\d+)\."
    a=re.search(mv,checked_output([str(cc),"--version"]))
    b=re.search(mv,checked_output([str(cxx),"--version"]))
    if not (a and b and a[1]==b[1] and int(a[1])>=20):
        return False
    try:
        with tempfile.TemporaryDirectory(prefix="uno-clang-probe-") as t:
            t=Path(t)
            (t/"probe.c").write_text("#include <stdint.h>\nint main(void){return sizeof(uint64_t)!=8;}\n")
            (t/"probe.cpp").write_text(
                "#include <format>\n#include <expected>\n#ifndef __GLIBCXX__\n#error Need libstdc++\n#endif\n"
                'extern "C" void uno_required_new_stl() asm("_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE15_M_replace_coldEPcmPKcmm");\n'
                'void (*volatile uno_required_link)() = &uno_required_new_stl;\n'
                'int main(){std::expected<int,int> v=42;return std::format("{}",*v)!="42" || uno_required_link==nullptr;}\n')
            opts=stdlib14_flags(cxx)
            for exe,path,args in ((cc,"probe.c",[a for a in opts if a.startswith("--gcc-install-dir=")]),(cxx,"probe.cpp",["-std=c++23",*opts])):
                result=subprocess.run([str(exe),*args,str(t/path),"-o",str(t/"probe")],timeout=30,
                                      capture_output=True,text=True,errors="replace",env=clean_launcher_env())
                if result.returncode:
                    print(f"Compiler preflight failed for {exe}: {(result.stderr or result.stdout).strip()[-1000:]}",file=__import__("sys").stderr,flush=True)
                    return False
                result=subprocess.run([str(t/"probe")],timeout=15,capture_output=True,
                                      text=True,errors="replace",env=clean_launcher_env())
                if result.returncode:
                    print(f"Compiler runtime preflight failed for {exe}: {(result.stderr or result.stdout).strip()[-1000:]}",file=__import__("sys").stderr,flush=True)
                    return False
        return True
    except (subprocess.SubprocessError,OSError,RuntimeError):
        return False

def native_compiler():
    requested=(os.getenv("CC"),os.getenv("CXX"))
    if all(requested):
        yield tuple(shutil.which(x) for x in requested)
    yield (shutil.which("clang"),shutil.which("clang++"))
    for v in range(25,19,-1):
        yield (shutil.which(f"clang-{v}"),shutil.which(f"clang++-{v}"))

def compiler():
    override=os.environ.get("UNO_LINUX_TOOLCHAIN")
    if override:
        root=Path(override).expanduser().absolute()/"bin"
        if compiler_ok(root/"clang", root/"clang++"):
            return root/"clang",root/"clang++"
        raise RuntimeError("UNO_LINUX_TOOLCHAIN does not provide a working Clang 20+ C/C++23 toolchain with GNU libstdc++ 14.")
    seen=set()
    for cc,cxx in native_compiler():
        if cc and cxx and (cc,cxx) not in seen:
            seen.add((cc,cxx))
            if compiler_ok(cc,cxx):
                print(f"Using installed compiler: {cxx}",flush=True)
                return Path(cc),Path(cxx)
    reference=HERE/"linux-toolchain"
    # Include the matching wrapper scripts in the cache identity.
    lockfile=TOOLCHAIN016_LOCK
    sha=hashlib.sha256(b"uno-clang21-sdk016-cache-v1\0"+b"".join((reference/n).read_bytes() for n in
                               ("sdk016-toolchain-lock.json","clang-016","llvm-016"))).hexdigest()
    home=CACHE/"clang21-sdk016"
    with lock(home/"install.lock"):
        dest,cached=repairable_cache(home,sha,lambda d:compiler_ok(d/"bin/clang", d/"bin/clang++"))
        cc,cxx=dest/"bin/clang",dest/"bin/clang++"
        if cached:
            print("Reusing cached Clang and its build libraries.",flush=True)
            return cc,cxx
        packages=json.loads(lockfile.read_text())["clang"]
        size=sum(i["size"] for i in packages.values())
        print(f"Downloading pinned Clang 21 and its build libraries ({(size+999999)//1000000} MB). No system changes.",flush=True)
        with tempfile.TemporaryDirectory(prefix=".fetch-",dir=home) as folder:
            t=Path(folder)
            def package(item):
                n,m=item
                path=t/(n+".deb")
                fetch(Pin((m["url"],),m["size"],m["sha256"]),path)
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
            shutil.copyfile(reference/"clang-016",b/"clang"); (b/"clang").chmod(0o755)
            (b/"clang++").symlink_to("clang")
            for n in ("ld.lld","llvm-ar","llvm-ranlib"):
                shutil.copyfile(reference/"llvm-016", b/n); (b/n).chmod(0o755)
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
    policy=read_policy(SDK016_ROOT/"manifest.json")
    override=os.getenv("UNO_REXSDK")
    if override:
        path=Path(override).expanduser().absolute()
        problem=sdk_tree_error(path,policy,env=clean_launcher_env())
        if problem:
            raise RuntimeError("UNO_REXSDK must point to the exact qualified source-built 0.16 SDK: "+problem)
        return path
    return provision_sdk(SDK016_ROOT/policy["archive"]["name"],
                         Path(existing)/"sdk-v0.16.0.0-x86_64",policy,env=clean_launcher_env())

# The exact source-built 0.16 SDK uses GNU libstdc++ 14. Refuse ABI mixing.
def stdlib14_flags(cxx):
    def flags(root):
        install=root/"lib/gcc/x86_64-linux-gnu/14"; multi=root/"include/x86_64-linux-gnu/c++/14"
        if not (install/"crtbegin.o").is_file() or not (root/"include/c++/14/version").is_file() or not (multi/"bits/c++config.h").is_file(): return None
        return [f"--gcc-install-dir={install}","-isystem",str(multi)]
    def works(args):
        if args is None:return False
        try:
            p=subprocess.run([str(cxx),*args,"-std=c++23","-dM","-E","-x","c++","-"],input="#include <version>\n",text=True,capture_output=True,check=True,timeout=20,env=clean_launcher_env())
            return "#define _GLIBCXX_RELEASE 14\n" in p.stdout
        except (OSError,subprocess.SubprocessError):return False
    override=os.getenv("UNO_GCC14_ROOT")
    if override:
        opts=flags(Path(override).expanduser().resolve())
        if not works(opts):raise RuntimeError("UNO_GCC14_ROOT must provide a working GNU libstdc++ 14 development tree (usr directory).")
        return opts
    if works([]):return []
    opts=flags(Path("/usr"))
    if works(opts):return opts
    packages=json.loads(TOOLCHAIN016_LOCK.read_text())["gcc14"]
    sig=hashlib.sha256(TOOLCHAIN016_LOCK.read_bytes()+b"gcc14-sdk016-v1").hexdigest()
    home=CACHE/"gcc14-sdk016";home.mkdir(parents=True,exist_ok=True)
    with lock(home/".lock"):
        dest,cached=repairable_cache(home,sig,lambda p:works(flags(p/"usr")))
        if not cached:
            with tempfile.TemporaryDirectory(prefix="uno-gcc14-",dir=home) as tmp:
                tmp=Path(tmp);root=tmp/"root";root.mkdir()
                for name,m in sorted(packages.items()):
                    archive=tmp/(name+".deb")
                    fetch(Pin((m["url"],),m["size"],m["sha256"]),archive);unpack_deb(archive,root)
                runtime=checked_output([str(cxx),"--print-file-name=libstdc++.so.6"]).strip()
                lib=Path(runtime)
                if not lib.is_absolute() or not lib.is_file():raise RuntimeError("The local compiler cannot locate a compatible libstdc++.so.6. Install GNU libstdc++ 14 development/runtime files.")
                libs=root/"usr/lib/x86_64-linux-gnu";libs.mkdir(parents=True,exist_ok=True)
                if not (libs/"libstdc++.so.6").exists():shutil.copyfile(lib,libs/"libstdc++.so.6")
                if not works(flags(root/"usr")):raise RuntimeError("The verified GNU 14 headers failed their compiler preflight.")
                (root/"receipt.sha256").write_text(sig+"\n");root.rename(dest)
        opts=flags(dest/"usr")
        if not works(opts):raise RuntimeError("Cached GNU 14 headers failed their compiler preflight.")
        return opts

def cmake_abi_flags(cxx):
    import shlex
    opts=stdlib14_flags(cxx)
    lld=next((str(p) for p in (Path(cxx).parent/"ld.lld",Path(cxx).parent/"ld.lld-21",Path(cxx).parent/"ld.lld-20") if p.is_file() and checked_output([str(p),"--version"])),None)
    if not lld:lld=next((shutil.which(n) for n in ("ld.lld-23","ld.lld-22","ld.lld-21","ld.lld-20","ld.lld") if shutil.which(n)),None)
    if not lld:raise RuntimeError("ReXGlue 0.16 requires lld; install lld or use the portable compiler.")
    # CMake strips a matching pair of leading/trailing quotes from -D values.
    # Keep the GCC option name outside the shell quoting so paths containing
    # blanks or non-ASCII characters survive CMake's cache and Ninja's shell.
    def flags(args):
        return " ".join("--gcc-install-dir="+shlex.quote(a.split("=",1)[1]) if a.startswith("--gcc-install-dir=") else shlex.quote(a) for a in args)
    return ["-DCMAKE_CXX_FLAGS:STRING="+flags(opts),"-DCMAKE_C_FLAGS:STRING="+flags([a for a in opts if a.startswith("--gcc-install-dir=")]),"-DREXGLUE_LLD:FILEPATH="+lld]
