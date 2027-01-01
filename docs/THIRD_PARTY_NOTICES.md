# Third-party sources and notices

These notes cover UNO 2.0.0. Paths are relative to the repository root. Each platform's licensing ZIP on the [v2.0.0 release](https://github.com/BlashtedPC/Uno-2006-Xbox-360-Recompilation/releases/tag/v2.0.0) (`Windows.Licensing.zip`, `Linux.Licensing.zip`, `Android.Licensing.zip`) holds the full corresponding source, license texts and LGPL relink kit.

- **ReXGlue SDK 0.16.0** (BSD 3-Clause, with portions derived from Xenia): https://github.com/rexglue/rexglue-sdk. The SDK files changed for UNO are in `source/sdk-source`; the license is in `source/licenses/ReXGlue.txt`, and component licenses are under `source/licenses/rexglue`, `source/platforms/linux/licenses` and `source/platforms/android/notices`. The `rexglue` build tool includes GPL-licensed code from GNU binutils; see the SDK notices.
- **RexLiveless Guide**: based on https://github.com/SolarCookies/RexLiveless, which publishes no general license. The Guide source, fonts and artwork used by UNO are included under `port/host/thirdparty/rexglue_guide` in each platform's tree. The project owner has confirmed permission to redistribute them; this is not an independently verified upstream grant, and no rights to that artwork are passed on.
- **RecompAchievements SDK, cJSON, rcheevos**: license files are alongside each copy in `port/thirdparty`.
- **OpenXR SDK 1.1.53** (Apache 2.0) and **JsonCpp**: see `source/licenses`.
- **SDL3, LLVM, FFmpeg, libmspack, nlohmann/json, stb, toml++**: see `source/licenses`, the platform notice folders and the licensing ZIPs.
- **Android tooling notices** (NDK, apksig, SaveDoor): `source/platforms/android/notices`.
- **Discord Social SDK**: proprietary. The raw SDK is not included; obtain it from the Discord developer portal. Its terms apply to builds that use it.
- **Controller prompt icons** (Kenney, CC0) and **Selawik font** (OFL): see `source/licenses`.
- **Voice chat:** [Opus](https://opus-codec.org) (BSD), [WebRTC audio processing](https://gitlab.freedesktop.org/pulseaudio/webrtc-audio-processing) (BSD, with a patent grant) and [Abseil](https://github.com/abseil/abseil-cpp) (Apache 2.0): see `source/licenses`.
- **Country flags**: public-domain Flagpedia flags; see `source/UNO-Country-Flags.txt`.

No game executable, original game content, title update, disc image, music, signing keys, player profiles or generated game code is included. No license is assigned to the original UNO game or its assets. This is a notices document, not a project license.
