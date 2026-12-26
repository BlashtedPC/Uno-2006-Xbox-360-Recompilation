"""Restore the source-compiling v1.6.3 port in a fresh directory. No game is downloaded or included."""
from pathlib import Path, PurePosixPath
import argparse, hashlib, json, re, shutil, urllib.request, zipfile
R=Path(__file__).resolve().parents[1]; L=json.loads((R/'source-tools/release-source-lock.json').read_text()); H=lambda b:hashlib.sha256(b).hexdigest(); G=lambda b:hashlib.sha1(b'blob '+str(len(b)).encode()+b'\0'+b).hexdigest(); N=lambda b:b.replace(b'\r\n',b'\n')
def rel(n):
 p=PurePosixPath(n);assert not p.is_absolute() and p.parts and '..' not in p.parts and ':' not in n and '\\' not in n,n;return p
def put(root,n,b):
 q=root/rel(n);assert q.resolve().is_relative_to(root.resolve()) and not q.exists(),str(q);q.parent.mkdir(parents=True,exist_ok=True);q.write_bytes(b)
def patch(original,delta):
 # Strict application of the generated per-file unified patch. Reject wrong context/counts, never fuzzy-patch.
 lines=original.decode('utf8').splitlines(keepends=True); p=delta.decode('utf8').splitlines(keepends=True); assert p[0].startswith('--- ') and p[1].startswith('+++ ')
 out=[]; at=0; i=2
 while i<len(p):
  m=re.fullmatch(r'@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@.*\n?',p[i]); assert m,p[i]; old=int(m.group(1)); oc=int(m.group(2) or 1); nc=int(m.group(4) or 1); start=old-1 if oc else old;assert start>=at;out.extend(lines[at:start]);at=start; a=b=0;i+=1
  while i<len(p) and not p[i].startswith('@@ '):
   s=p[i];assert s[0] in ' +-';v=s[1:]
   if s[0] in ' -':assert at<len(lines) and lines[at]==v,(at,s[:80]);at+=1;a+=1
   if s[0] in ' +':out.append(v);b+=1
   i+=1
  assert (a,b)==(oc,nc),(a,b,oc,nc)
 out.extend(lines[at:]);return ''.join(out).encode('utf8')
def upstream(row,cache):
 n=row['path'];rel(n); want=row['blob']
 if cache:raw=(cache/n).read_bytes()
 else:
  req=urllib.request.Request(f"https://raw.githubusercontent.com/SolarCookies/RexLiveless/{L['rexliveless_commit']}/{n}",headers={'User-Agent':'UnoRecomp-source-bootstrap'});raw=urllib.request.urlopen(req,timeout=30).read(16*1024*1024+1);assert len(raw)<=16*1024*1024
 if G(raw)!=want:raw=N(raw)
 assert G(raw)==want,('upstream identity mismatch',n);return raw
def materialize(platform,dest,cache,release):
 dest=dest.resolve();assert not dest.exists() and not dest.is_relative_to(R.resolve()),'Choose a fresh output outside the repo';dest.mkdir(parents=True)
 source=R/'port' if platform=='windows' else R/'platforms'/platform/'port';assert source.is_dir();shutil.copytree(source,dest/'port')
 guide=dest/'port/thirdparty/rexglue_guide'; guide.mkdir(parents=True)
 for row in L['guide'][platform]:
  n=row['path'];mode=row['mode']
  if mode=='added':data=(R/rel(row['source'])).read_bytes()
  else:
   data=upstream(row,cache)
   if mode=='patch':data=patch(data,(R/rel(row['source'])).read_bytes())
   if row.get('crlf'):data=N(data).replace(b'\n',b'\r\n')
   if row.get('mixed_crlf_lines'):
    chunks=data.split(b'\n'); indices=set(row['mixed_crlf_lines']);data=b'\n'.join(c+(b'\r' if i in indices else b'') for i,c in enumerate(chunks))
  assert H(data)==row['sha256'],('restored guide identity mismatch',platform,n);put(guide,n,data)
 if platform in ('windows','linux'):
  assert release and release.is_file() and hashlib.file_digest(release.open('rb'),'sha256').hexdigest()==L['release_tags'][platform],'Provide the exact public v1.6.3 desktop ZIP; only pinned dependencies are copied from it.'
  spec=L['desktop'][platform]; pfx=R if platform=='windows' else R/'platforms/linux'
  with zipfile.ZipFile(release) as z:
   for row in spec['dependency_entries']:
    n=row['path']; data=z.read(n);assert H(data)==row['sha256'],n;put(dest,n,data)
   for n in spec['normal_release_files']:
    path=R/'release-reference/windows/recomplauncher.json' if platform=='windows' and n=='recomplauncher.json' else pfx/rel(n)
    data=path.read_bytes();assert H(data)==H(z.read(n)),n;put(dest,n,data)
  # Linux ZIP stores entry modes; restore executable bits (meaningful on Linux).
  if platform=='linux':
   for n in ('Start UNO','UNO Settings','Start UNO.sh','UNO Settings.sh','SteamOS Setup.sh','tools/uno-python','tools/linux-toolchain/clang','tools/linux-toolchain/ld.lld','tools/linux-toolchain/llvm-ar'):
    q=dest/n
    if q.is_file():q.chmod(q.stat().st_mode|0o111)
 else:
  # Android is a source stage, not a rebuilt/signable APK. SDK and packaging requirements are in BUILDING.md.
  for n in ('app','native-builder','runtime-source'):shutil.copytree(R/'platforms/android'/n,dest/n)
 assert not (dest/'port/host-objects').exists() and not (dest/'port/generated/default').exists()
 print('Restored',platform,'Guide files:',len(L['guide'][platform]),'to',dest)
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--platform',choices=('windows','linux','android'),required=True);p.add_argument('--out',type=Path,required=True);p.add_argument('--rex-cache',type=Path,help='Optional checkout of the exact pinned RexLiveless revision; no need to fetch it per file.');p.add_argument('--release',type=Path,help='Exact v1.6.3 desktop release ZIP, required for Windows/Linux.');a=p.parse_args();materialize(a.platform,a.out,a.rex_cache,a.release)
