#pragma once
#if defined(UNO_LINUX_STOCK_SDK)
#include <atomic>
#include <span>
#include <SDL3/SDL_keyboard.h>
#if defined(UNO_ANDROID_PORT)
#include <SDL3/SDL_timer.h>
#include "uno_android_voice.h"
#endif
#include <rex/cvar.h>
#include "uno_guide_profile.h"
namespace uno::linux_runtime {
inline std::atomic<bool> push_to_talk{false};
inline void UpdatePushToTalk(bool allow) {
  auto key = rex::cvar::GetFlagByName("uno_push_to_talk_key");
  int count = 0;
  const bool* keyboard = SDL_GetKeyboardState(&count);
  const auto sc = SDL_GetScancodeFromName(key.c_str());
  push_to_talk.store(allow && SDL_GetKeyboardFocus() && sc > SDL_SCANCODE_UNKNOWN &&
      sc < count && keyboard && keyboard[sc], std::memory_order_relaxed);
}
}
namespace rex::input::mnk {
inline void SetUnoLobbyControls(bool) {}
inline bool IsUnoPushToTalkHeld() {
#if defined(UNO_ANDROID_PORT)
  if (!uno::android_voice::foreground.load()) return false;
  const auto observed=uno::android_voice::touch_updated.load();
  if (uno::android_voice::touch_held.load() && SDL_GetTicks()-observed<200) return true;
#endif
  return uno::linux_runtime::push_to_talk.load(std::memory_order_relaxed);
}
}
namespace rex::kernel::xboxkrnl {
#if defined(UNO_LINUX_CAPTURE_BRIDGE) || defined(UNO_ANDROID_CAPTURE_BRIDGE)
void InitUnoUsbCamHost();
void StopUnoUsbCamHost();
void SetUsbCamHostCaptureAllowed(bool);
bool IsUsbCamHostDeviceAvailable();
#else
inline void SetUsbCamHostCaptureAllowed(bool) {}
inline bool IsUsbCamHostDeviceAvailable() { return false; }
#endif
}
namespace rex::cvar {
inline bool SaveConfigBooleans(const std::filesystem::path& path,
                               std::span<const std::pair<std::string_view,bool>> fields) {
  auto profile = uno::ReadGuideProfile(path);
  if (!profile) return false;
  uno::GuideSettingsValues edits;
  for (const auto& [key, value] : fields)
    edits.emplace(key, value ? "true" : "false");
  return uno::SaveGuideProfile(path, *profile, edits);
}
}
#endif
