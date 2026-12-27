#pragma once
#include "uno_android_voice.h"
#include "uno_android_guide_button.h"

namespace uno::android_ui {
inline bool DrawTouchTalk(const ImGuiViewport& vp,bool enabled) {
  static uno::android_voice::Hold hold;
  enabled = enabled && TouchControlsEnabled();
  const auto box=GuideTouchBox(vp,2);
  unsigned count=0;
  std::uint64_t device_id=0,finger_id=0;
  bool inside=false;
  const bool active=enabled && uno::android_voice::foreground.load() && SDL_GetKeyboardFocus();
  if (enabled) {
    int devices=0;
    auto* ids=SDL_GetTouchDevices(&devices);
    for (int d=0;ids && d<devices;++d) {
      if (SDL_GetTouchDeviceType(ids[d])!=SDL_TOUCH_DEVICE_DIRECT) continue;
      int touches=0;
      auto** fingers=SDL_GetTouchFingers(ids[d],&touches);
      for (int i=0;fingers && i<touches;++i) {
        if (!fingers[i]) continue;
        ++count;
        device_id=ids[d];
        finger_id=fingers[i]->id;
        const float x=vp.Pos.x+vp.Size.x*fingers[i]->x;
        const float y=vp.Pos.y+vp.Size.y*fingers[i]->y;
        inside=x>=box.lo.x && x<box.hi.x && y>=box.lo.y && y<box.hi.y;
      }
      SDL_free(fingers);
    }
    SDL_free(ids);
  }
  const bool held=hold.Update(active,count,device_id,finger_id,inside);
  uno::android_voice::touch_updated.store(SDL_GetTicks());
  uno::android_voice::touch_held.store(held);
  if (!enabled) return false;
  // The tap bridge will deliver the release as a click. Consume it here so
  // push-to-talk never forwards a press to a card or guest menu.
  return DrawGuideTouchButton(ImGui::GetForegroundDrawList(),vp,held?"Talking":"Hold to Talk",2);
}
}

