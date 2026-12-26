# Building UNO (2006) Recompilation v1.6.3 from source

This repository contains the authored Windows, Linux and Android port source corresponding to the December 17 v1.6.3 release line, the actual local build/launcher scripts, platform-specific source, the RexLiveless modifications, and SDK source/licensing references. A separate release 2.0 is in development; it is not this tree. Original UNO game content and Title Update 5 are required from the player and must never be committed. No locally recompiled game binary or generated title source is distributed here.

## Layout

- `port/`: Windows native title, Guide integration, CMake, and preparer source.
- `platforms/linux/port/`: Linux native title and preparer source; `platforms/linux/tools/` has the released native setup/launcher source.
- `platforms/android/port/`: Android native title; `app/` and `native-builder/` contain the Java/setup JNI sources, versioned manifests, and runtime overlays. Android setup is the final public 106301 updater hotfix, not the earlier 106300 candidate.
- `patches/rexliveless/`: platform-specific textual changes and new source files. The upstream Guide is linked at its exact revision instead of copying its unchanged source and artwork without an explicit upstream license.
- `sdk-source/`: matching ReXGlue/FFmpeg/libmspack/SDL source and modification evidence, license notices and source archive references. Larger upstream source archives remain in the separately published platform licensing ZIPs.
- `release-reference/`: original public precompiled-host-object CMake definitions and Windows manifest for comparison. The ordinary `port/CMakeLists.txt` builds the authored C++ files instead of taking precompiled host objects; the title's recompiled code is generated locally.

## 1. Windows

Prerequisites: Windows x64, Python 3.10+, Visual Studio Build Tools with C++/Windows SDK, Clang, CMake and Ninja. The released setup's documented dependency checks remain applicable. Download the exact [v1.6.3 Windows tools ZIP](https://github.com/BlashtedPC/Uno-2006-Xbox-360-Recompilation/releases/tag/v1.6.3); the materializer accepts only its recorded SHA-256 and uses it for the SDK/toolchain binaries and the existing small preparer for convenience. The preparer's C++ is included and may be built separately in a suitable x64 developer environment.

From the repository root, use a new output directory (replace the example paths):

```powershell
py -3 .\source-tools\materialize.py --platform windows --release "C:\Downloads\UnoRecomp-v1.6.3-Windows-x64.zip" --out "C:\UNO-source-build"
```

Optional: add `--rex-cache` with a local checkout of the exact upstream RexLiveless revision noted in `source-tools/release-source-lock.json`. Otherwise the script fetches the pinned public upstream dependency files, verifies each Git blob identity, applies the project's source patches without fuzzy matching, and checks the restored SHA-256 hashes. It does not fetch any game content or protected music.

Launch `Start UNO.cmd` from the materialized folder. Use your own compatible UNO and Title Update 5 inputs when prompted. `tools/build-uno.ps1` verifies the supplied files, generates only the local recompiled source in the staging folder, configures CMake using the pinned SDK, and invokes Ninja to compile the port and local title code. The source stage does not include `host-objects` or `generated/default`. Do not commit those generated outputs.

A source preparer can be compiled independently, using the x64 Visual Studio environment with Clang and Windows SDK (from the materialized folder):

```powershell
clang-cl /std:c++latest /EHsc /O2 /Fe:uno_2006_prepare-source.exe port/src/uno_tu5_prepare.cpp /link winhttp.lib shell32.lib user32.lib
```

## 2. Linux

Prerequisites: Linux x86-64 (desktop or compatible SteamOS), Python 3, the supported Clang/CMake/Ninja toolchain and native system dependencies. Download the exact [v1.6.3 Linux tools ZIP](https://github.com/BlashtedPC/Uno-2006-Xbox-360-Recompilation/releases/tag/v1.6.3).

```sh
python3 source-tools/materialize.py --platform linux --release "$HOME/Downloads/UnoRecomp-v1.6.3-Linux-x64.zip" --out "$HOME/UNO-source-build"
cd "$HOME/UNO-source-build"
./Start\ UNO.sh
```

`tools/uno_toolchain.py`, `tools/uno_linux.py`, and the launcher source describe the native dependency, compile and link flow. The source stage intentionally uses source-compiling CMake rather than shipped host objects. Use your own verified game and TU5 as required. SteamOS launcher setup and settings scripts are included. Keep the original release's binary/toolchain and licensing ZIP available for exact matching dependencies. This reconstructed source layout has been hash-checked; a full clean native Linux compilation of this newly exported tree has not been run.

## 3. Android

Android v1.6.3 Setup is an arm64 player-side builder. This repository does not contain a signing key, compiled DEX or APK, or originally obtained game/media. The published 106301 APK is the pinned reference for the exact SDK/NDK binaries and signed version, not a build result distributed inside this repository. To restore the native port source (platform-local output):

```sh
python3 source-tools/materialize.py --platform android --out ./../UNO-android-source
```

The source contains the Java Setup (final updater), game shell and JNI/native compiler/preparer sources under `platforms/android/`. Setup's DEX can be built separately with Java, Android API 35, apksig 8.7.3, R8/D8 8.7.18, and the SDL Java sources matching the runtime SDK variant:

```sh
python3 source-tools/build-android-setup-dex.py --android-jar /path/to/android.jar --apksig /path/to/apksig-8.7.3.jar --r8 /path/to/r8-8.7.18.jar --sdl-java /path/to/SDL/android-project/app/src/main/java/org/libsdl/app --out /path/to/new-dex-output
```

The source assembly checks the Setup DEX identity and retains the actual versioned manifests. The original app icon/banner and other artwork are not republished in this source package; use rights-cleared artwork for a new build. The Android native toolset is pinned by SHA-256 with its published version and includes the licensed runtime/toolchain dependencies. A fresh full native Android toolset rebuild and a signed complete APK from this new repository tree are not yet verified; use your own authorized signing identity when packaging. The source/export does not change the current published release or player data.

## Reproducibility evidence

`SOURCE-VALIDATION.json` records the actual release digests, matching source-bearing archive entries, Guide patch reconstruction results and exact Setup DEX verification. The release ZIPs shipped prebuilt host objects; retained sources and source-compiling CMake are supplied here with explicit provenance. This is not a claim that every native object has been rebuilt byte-for-byte or that the entire SDK has been independently rebuilt from source. The existing three licensing archives contain the corresponding upstream source snapshots/notices and relink materials. Maintain them with any release. Report any mismatch, do not silently substitute a different SDK or title update.
