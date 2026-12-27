from pathlib import Path
import zipfile,io,json,hashlib,copy,struct
r=Path(__file__).resolve().parent;a=r.parent
old=a/'android-posix-clock-fix-private-r10/apk/UnoRecomp-v2.0.0-android-arm64-SDK016-PRIVATE-200076.apk'
h=lambda b:hashlib.sha256(b).hexdigest();hf=lambda p:hashlib.file_digest(p.open('rb'),'sha256').hexdigest()
assert hf(old)=='aa55925852bf2688ace9288ddd180cf3c8d315241dbb0148d3b6c96e8d430033'
def bump(data,old_version):
 pos=struct.unpack_from('<H',data,2)[0];mapping=[];found=[]
 while pos<len(data):
  kind,head,size=struct.unpack_from('<HHI',data,pos);assert 8<=head<=size and pos+size<=len(data)
  if kind==0x180:mapping=[struct.unpack_from('<I',data,x)[0] for x in range(pos+head,pos+size,4)]
  if kind==0x102:
   ext=pos+head;start,stride,count=struct.unpack_from('<HHH',data,ext+8)
   for i in range(count):
    off=ext+start+i*stride;name=struct.unpack_from('<I',data,off+4)[0]
    if name<len(mapping) and mapping[name]==0x0101021b:assert data[off+15]==0x10;found.append(off+16)
  pos+=size
 assert len(found)==1;at=found[0];assert struct.unpack_from('<I',data,at)[0]==old_version
 result=data[:at]+struct.pack('<I',200077)+data[at+4:];assert len(result)==len(data);return result
def replace(data,updates):
 out=io.BytesIO()
 with zipfile.ZipFile(io.BytesIO(data)) as a,zipfile.ZipFile(out,'w',allowZip64=False) as z:
  oldpins={n:h(a.read(n)) for n in a.namelist()};assert set(updates)<=set(oldpins)
  for i in a.infolist():z.writestr(copy.copy(i),updates.get(i.filename,a.read(i)))
 b=out.getvalue()
 with zipfile.ZipFile(io.BytesIO(b)) as z:
  assert z.testzip() is None and set(z.namelist())==set(oldpins)
  assert {n for n in oldpins if h(z.read(n))!=oldpins[n]}==set(updates)
 return b
with zipfile.ZipFile(old) as a:
 oldtool=a.read('assets/uno-toolset.zip');cfg=json.loads(a.read('assets/uno-toolset.json'));assert h(oldtool)==cfg['sha256']
 with zipfile.ZipFile(io.BytesIO(oldtool)) as t:
  shell=t.read('shell/uno-app-shell.zip');assert h(shell)==cfg['game_shell_sha256']
  with zipfile.ZipFile(io.BytesIO(shell)) as s:
   j=json.loads(s.read('assets/recomplauncher.json'));jold=copy.deepcopy(j);gman=bump(s.read('AndroidManifest.xml'),200071)
   settings=j['settings'];assert len(settings)==30;assert sum(x['id']=='anisotropic' for x in settings)==1
   j['settings']=[x for x in settings if x['id']!='anisotropic'];anti=next(x for x in j['settings'] if x['id']=='anti_aliasing')
   anti['defaults']['gpu.xenos/swap_post_effect']='"none"'
   j['config'][0]['always'].update({'ui/video_mode_refresh_rate':'60.0','gpu/vblank_rate':'60.0','gpu/frame_limit':'30.0'})
   ensure=j['config'][0]['ensure'];ensure['gpu.xenos/swap_post_effect']='"none"';ensure.pop('gpu/anisotropic_override');ensure['uno/discord_presence']='true'
   # Keep all other settings/choices and user-persisted config values intact.
   assert len(j['settings'])==29 and [x['id'] for x in anti['choices']] if False else len(j['settings'])==29
   assert [x['label'] for x in anti['choices']]==['Off','FXAA']
   for x in j['settings']:
    if x['id']!='anti_aliasing':assert x==next(y for y in jold['settings'] if y['id']==x['id']),x['id']
   assert 'anisotropic' not in json.dumps(j)
   assert j['config'][0]['ensure']['gpu.xenos/swap_post_effect']=='"none"'
   patch=(json.dumps(j,indent=2)+'\n').encode()
   shell_new=replace(shell,{'assets/recomplauncher.json':patch,'AndroidManifest.xml':gman})
   tool_new=replace(oldtool,{'shell/uno-app-shell.zip':shell_new})
   cfg.update(sha256=h(tool_new),game_shell_sha256=h(shell_new));cfg_new=json.dumps(cfg,separators=(',',':')).encode()
   (r/'toolset/uno-toolset.zip').write_bytes(tool_new);(r/'toolset/uno-toolset.json').write_bytes(cfg_new);(r/'recomplauncher.json').write_bytes(patch)
   outer=bump(a.read('AndroidManifest.xml'),200076)
   updates={'AndroidManifest.xml':outer,'assets/uno-toolset.zip':tool_new,'assets/uno-toolset.json':cfg_new}
   out=r/'apk/UnoRecomp-v2.0.0-android-arm64-SDK016-UNSIGNED-PRIVATE-200077.apk'
   with zipfile.ZipFile(out,'x',allowZip64=False) as z:
    for n in a.namelist():
     align=16384 if n.startswith('lib/') else 4
     at=z.fp.tell()+30+len(n.encode('ascii'));zi=zipfile.ZipInfo(n)
     if at%align:
      pad=(-(at+6))%align;zi.extra=struct.pack('<HHH',0xd935,pad+2,align)+bytes(pad)
     z.writestr(zi,updates.get(n,a.read(n)),compress_type=zipfile.ZIP_STORED)
with zipfile.ZipFile(old) as a,zipfile.ZipFile(out) as z,out.open('rb') as raw:
 assert z.testzip() is None and set(z.namelist())==set(a.namelist())
 assert {n for n in a.namelist() if a.read(n)!=z.read(n)}==set(updates)
 nlib=0
 for i in z.infolist():
  align=16384 if i.filename.startswith('lib/') else 4;raw.seek(i.header_offset);head=raw.read(30);name_len,extra_len=struct.unpack_from('<HH',head,26)
  assert i.compress_type==zipfile.ZIP_STORED and (i.header_offset+30+name_len+extra_len)%align==0,i.filename;nlib+=align==16384
 assert nlib==24
 rep={'scope':'APK manifest parity only; no native, DEX, entitlement, or game source changes; no device test','version_code':200077,'prior_apk_sha256':hf(old),'sha256':hf(out),'bytes':out.stat().st_size,'changed':sorted(updates),'toolset_sha256':h(tool_new),'game_shell_sha256':h(shell_new),'game_manifest_version':200077,'settings_count':29,'manifest_sha256':h(patch),'native_entries_16k_aligned':nlib,'native_files_unchanged':True,'DEX_unchanged':True}
 (r/'apk/alignment-receipt.json').write_text(json.dumps(rep,indent=2));print(json.dumps(rep,indent=2))
