# UNO 2.0.0 Linux source (ReXGlue SDK 0.16.0)
  
This source archive preserves the actual port sources, Guide source/artwork, build scripts, dependency notices, and RecompLauncher manifests used by the paired Linux package. The user confirmed permission for the Guide source/artwork and dependency distribution review. No independent upstream permission claim is made. The original game, original executable, generated title sources, compiled title, raw Discord SDK binary and signing credentials are not included. No root README is included or replaced.

The player supplies UNO (Xbox 360, title 584107F3) and Title Update 5, then builds locally. Use exact ReXGlue SDK 0.16.0, C++23, CMake/Ninja and the platform installation tools from the matching runtime package. Run the normal setup/Play entry point. Setup extracts the player's inputs, generates the title code and compiles locally. For rebuildable SDK dependencies use the corresponding source and LGPL relink kit in Linux.Licensing.zip; download the proprietary Discord Social SDK through Discord's developer portal if rebuilding that optional provider. Do not mix in older SDK versions.

Linux uses Start UNO.sh and its Python setup scripts. The desktop launcher source is tools/uno_linux_launcher.c; use the matching Linux runtime package and exact SDK source/relink kit.

Source delivery does not claim live hardware or real-peer validation. The exact package verification and checksum receipts are separate.
