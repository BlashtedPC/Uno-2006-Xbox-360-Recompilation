# UNO 2.0.0 Android source
ReXGlue SDK 0.16.0, arm64-v8a, Android API29 minimum.

This archive contains the matching Android source tree: exact pinned host and third-party Guide sources, native bridges, local-builder source, codegen setup, Android manifests, Java SDL bindings, setup/game Java source and exact local compile plan. The original game, original executable, generated guest code, compiled game, raw Discord SDK and signing credentials are not included. The user confirmed permission for inherited Guide source/artwork and dependency redistribution review on 2026-12-27; upstream permission was not independently verified.

Build dependencies: Android NDK r30; Android API35 android.jar; JDK25 (javac --release 11 game and --release 17 setup); D8/R8 8.7.18 --min-api 29, Setup --release; apksig 8.7.3; official Discord Social SDK 1.11.25943 obtained directly by the developer; Python for local packaging. Include matching 0.16 runtime SDK source and compiler sources from Android.Licensing.zip, not the old SDK.

Player setup requires their own UNO Xbox 360 files and TU5. The local setup builds and links title code on their device. Both Java DEX files in the signed 200077 APK have been rebuilt byte-for-byte from the exact sources and tools. The native SDK and title source correspond to the actual built ARM64 runtime and tested source reconstruction. No hardware/device upgrade or live peer test was performed on this .16 candidate.

For actual native build options, see plan and correspondence receipts, matching SDK/LLVM/OpenXR source archives and notices in Android.Licensing.zip. This is a source delivery, not a complete emulator/disc image. No README in the public repository has been changed.
