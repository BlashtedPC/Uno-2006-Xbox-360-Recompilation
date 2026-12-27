# Building UNO 2.0.0 (ReXGlue SDK 0.16.0)
  
This folder is the source tree for the Windows port, with corresponding Linux and Android source trees under platforms/. It intentionally excludes original game files, original executable (XEX/XEXP), game assets, generated guest code, compiled title, raw Discord SDK binaries and signing credentials. The project owner confirmed permission for inherited Guide source/artwork and dependency review.

- Windows: provide your own UNO Xbox 360 title and TU5; use the native setup/source scripts and ReXGlue 0.16.0 with the compatible Windows C++23 tools/CMake/Ninja. See Windows-BUILDING.md and the matching Windows.Licensing.zip for SDK corresponding source and the relink kit. The Windows launcher manifest is recomplauncher.json.
- Linux: identical player-owned inputs, platform setup scripts and exact native Linux .16 SDK; see platforms/linux/BUILDING.md. Use the platform-specific RecompLauncher JSON packaged with the Linux release. Linux.Licensing.zip contains native SDK/XR source and SDK LGPL relink kit.
- Android: local player-owned build, ARM64 API29 minimum, NDK r30, JDK/Android API/D8 instructions in platforms/android/BUILDING.md. Android.Licensing.zip contains exact matching SDK, LLVM and OpenXR source and SDK LGPL relink kit. Both DEX files were rebuilt byte-exact.

For all platforms, consult the separate licensing archives for corresponding dependency source, build instructions, license notices and verification receipts. Obtain the optional Discord Social SDK from the official developer portal rather than redistributing the standalone proprietary SDK. Do not mix older 0.15 runtime files. The game is an independent fan project, not an official Xbox service.
