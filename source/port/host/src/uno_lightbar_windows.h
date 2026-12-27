#pragma once
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_init.h>
#include <chrono>

namespace uno {
// The v0.15 SDL input driver owns the event pump and gamepad subsystem.
// Read only its shared devices; never add an extra per-present input pump.
// A compatible single physical Sony pad must be known before guest sampling.
class SdlCardLightbar {
 public:
  using Clock=std::chrono::steady_clock;
  ~SdlCardLightbar(){Reset();}
  SdlCardLightbar()=default;
  SdlCardLightbar(const SdlCardLightbar&)=delete;
  SdlCardLightbar& operator=(const SdlCardLightbar&)=delete;

  bool Prepare(bool enabled, Clock::time_point now=Clock::now()) {
    if(!enabled) {Reset(); rescan_={}; return false;}
    if(pad_ && !SDL_GamepadConnected(pad_)) {Reset(); rescan_={};}
    if(now<rescan_) return pad_!=nullptr;
    // Do not initialize a second input subsystem or poll on every draw.
    if (!(SDL_WasInit(SDL_INIT_GAMEPAD)&SDL_INIT_GAMEPAD)) {
      Reset();rescan_=now+std::chrono::seconds(1);return false;
    }
    rescan_=now+std::chrono::milliseconds(250);
    const auto id=FindSingleSonyPad();
    if(pad_ && id_!=id) Reset();
    if(!pad_ && id) {
      auto* candidate=SDL_OpenGamepad(id);
      if(candidate && SDL_GetBooleanProperty(SDL_GetGamepadProperties(candidate),
          SDL_PROP_GAMEPAD_CAP_RGB_LED_BOOLEAN,false)) {pad_=candidate;id_=id;}
      else if(candidate) SDL_CloseGamepad(candidate);
    }
    return pad_!=nullptr;
  }
  void SetColor(int rgb,Clock::time_point now=Clock::now()) {
    if(!pad_) return;
    const int value=rgb>=0&&rgb<=0xffffff?rgb:0;
    if(last_<0&&value==0) return; // never overwrite device state before first use
    if(value==last_) return;
    if(SDL_SetGamepadLED(pad_,Uint8(value>>16),Uint8(value>>8),Uint8(value)))last_=value;
    else {Reset();rescan_=now+std::chrono::seconds(1);}
  }
 private:
  static SDL_JoystickID FindSingleSonyPad(){
    int count=0;auto* ids=SDL_GetGamepads(&count);SDL_JoystickID selected=0;
    if(ids&&count==1&&!SDL_IsJoystickVirtual(ids[0])&&
       SDL_GetGamepadVendorForID(ids[0])==0x054c&&SDL_GetGamepadProductForID(ids[0])!=0x0e5f){
      const auto type=SDL_GetRealGamepadTypeForID(ids[0]);
      if(type==SDL_GAMEPAD_TYPE_PS4||type==SDL_GAMEPAD_TYPE_PS5)selected=ids[0];
    }
    SDL_free(ids);return selected;
  }
  void Reset(){
    if(pad_){
      if(SDL_GamepadConnected(pad_)&&last_>0)SDL_SetGamepadLED(pad_,0,0,0);
      SDL_CloseGamepad(pad_);
    }
    pad_=nullptr;id_=0;last_=-1;
  }
  SDL_Gamepad* pad_=nullptr;
  SDL_JoystickID id_=0;
  int last_=-1;
  Clock::time_point rescan_{};
};
using WindowsCardLightbar=SdlCardLightbar;
} // namespace uno
