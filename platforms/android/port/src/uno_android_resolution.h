#pragma once
#if defined(UNO_ANDROID_PORT)
#include <algorithm>
#include <array>
#include <string_view>
#include <SDL3/SDL.h>
namespace uno::android_resolution {
struct Mode { std::string_view name; int w,h; };
constexpr std::array<Mode,7> kModes{{
   {"854x480",854,480},{"540p",960,540},{"720p",1280,720},{"900p",1600,900},
   {"1080p",1920,1080},{"1440p",2560,1440},{"4k",3840,2160}
}};
inline Mode Display() {
  const auto display = SDL_GetPrimaryDisplay();
  const auto* mode = display ? SDL_GetCurrentDisplayMode(display) : nullptr;
  if (!mode) return kModes[4];
  return {"",std::max(mode->w,mode->h),std::min(mode->w,mode->h)};
}
constexpr bool Fits(const Mode& mode,const Mode& display) {
  return mode.w <= display.w && mode.h <= display.h;
}
constexpr Mode Choose(const Mode& display,std::string_view requested,bool explicit_value) {
  if (explicit_value) {
    if (requested.empty()) requested = "720p"; // previous Android preset
    for (const auto& mode:kModes)
      if (mode.name == requested && Fits(mode,display)) return mode;
  }
  for (int i=4;i>=0;--i) if (Fits(kModes[i],display)) return kModes[i];
  return kModes.front(); // safe engine minimum on unusual low-resolution devices
}
}
#endif
