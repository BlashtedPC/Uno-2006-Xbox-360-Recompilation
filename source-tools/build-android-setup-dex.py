"""Build the UNO 1.6.3 Android Setup Java DEX with the matching SDK tools. No signing or game data."""
import argparse, hashlib, os, subprocess, zipfile, json
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
for n in ('android-jar','apksig','r8','sdl-java','out'):p.add_argument('--'+n,type=Path,required=True)
a=p.parse_args(); root=Path(__file__).resolve().parents[1]; setup=root/'platforms/android/app/setup'; out=a.out.resolve(); assert not out.exists(); classes=out/'classes'; dex=out/'dex'; classes.mkdir(parents=True);dex.mkdir()
sdl=sorted(a.sdl_java.glob('*.java'));assert sdl and any(x.name=='SDLActivity.java' for x in sdl)
main=sorted((setup/'java').rglob('*.java'));builder=setup/'builder'; sources=[*sdl,*main,builder/'SetupActivity.java',*sorted(x for x in builder.glob('*.java') if x.name not in {'NativeSetupActivity.java','LocalUnoCompiler.java','CatalogLaunch.java','SetupActivity.java','UpdateInputs.java','NativeCompilerProof.java'}),builder/'NativeSetupActivity.java',builder/'LocalUnoCompiler.java',builder/'CatalogLaunch.java',builder/'NativeCompilerProof.java',builder/'UpdateInputs.java']; assert all(x.is_file() for x in sources)
subprocess.run(['javac','--release','11','-encoding','UTF-8','-cp',os.pathsep.join(map(str,[a.android_jar,a.apksig])),'-d',str(classes),*map(str,sources)],check=True)
jar=out/'classes.jar'
with zipfile.ZipFile(jar,'x',zipfile.ZIP_DEFLATED) as z:
 for f in sorted(classes.rglob('*.class')):z.write(f,f.relative_to(classes).as_posix())
subprocess.run(['java','-cp',str(a.r8),'com.android.tools.r8.D8','--lib', str(a.android_jar),'--min-api','29','--output',str(dex),str(jar),str(a.apksig)],check=True)
actual={f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in dex.glob('classes*.dex')}; expected=json.loads((root/'source-tools/release-source-lock.json').read_text())['android']['setup_dex_sha256'];print(json.dumps({'actual':actual,'expected':expected,'exact_match':actual==expected},indent=2));assert actual==expected,'Different DEX; check source and tool versions before publishing.'
