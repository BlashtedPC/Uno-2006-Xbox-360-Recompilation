#pragma once
#include <algorithm>
#include <cfloat>
#include <cstdint>
#include <memory>
#include <string_view>
#include <SDL3/SDL.h>
#include <imgui.h>
#include <rex/settings_registry.h>
#include "steam_pointer_scope.h"
#include "steam_trackpad_sdl.h"
#include "steam_topology_probe.h"

namespace uno::steam015 {
inline uint64_t Tag(std::string_view text,uint64_t seed=1469598103934665603ull){for(unsigned char c:text){seed^=c;seed*=1099511628211ull;}return seed?seed:1;}
class PointerController {
 public:
  void Frame(ImGuiIO& io,recomp::steam_pad::Surface lane,uint64_t title,uint64_t scene,uint64_t page,uint64_t modal,bool focus,bool allowed) {
    using namespace recomp::steam_pad;
    const auto setting=REX_SETTINGS().Find("uno.steam_trackpad");
    const auto route=setting?setting.value()->GetText():std::string("auto");
    static const bool steam_launched=SDL_getenv("SteamAppId")||SDL_getenv("SteamGameId");
    const bool native=(route=="auto"||route=="native-right"||route=="native-left")&&!steam_launched;
    auto* view=ImGui::GetMainViewport();
    float mx=0,my=0;
    const auto buttons=SDL_GetMouseState(&mx,&my);
    const bool physical_moved=observed_mouse_&&(mx!=last_mouse_.x||my!=last_mouse_.y);
    observed_mouse_=true;last_mouse_={mx,my};
    if(physical_moved)seeded_=false;
    const bool eligible=allowed&&focus&&!buttons&&!physical_moved&&view&&view->Size.x>2&&view->Size.y>2;
    const auto surface=scope_.View(eligible?PointerSurface{lane,title,scene,page,modal,view->ID,
        view->Pos.x,view->Pos.y,view->Size.x,view->Size.y,io.DisplayFramebufferScale.x,io.DisplayFramebufferScale.y}:PointerSurface{});
    const bool watching=pad_.EnsureWatching(native);
    const auto id=static_cast<SDL_JoystickID>(probe_.Get(native&&eligible&&watching,SDL_GetTicksNS(),pad_.TopologyEpoch(),[]()->uint32_t{
      if(!SDL_WasInit(SDL_INIT_GAMEPAD))return 0;
      SDL_JoystickID found=0;int count=0;auto* ids=SDL_GetGamepads(&count);
      if(ids&&count==1&&!SDL_IsJoystickVirtual(ids[0])&&Identify(SDL_GetGamepadVendorForID(ids[0]),SDL_GetGamepadProductForID(ids[0]))==Family::triton)found=ids[0];
      SDL_free(ids);return found;
    }));
    // With no qualifying pad and no previously held lane, avoid taking the
    // event queue mutex and pumping invalid bindings every rendered frame.
    if(id||last_device_||down_)pad_.Pump(id,title,surface,route=="native-left"?Pad::left:Pad::right,focus,native,eligible,[&](const Pointer& event){
      if(event.click==Edge::cancel||!eligible){Cancel(io);return;}
      if(!seeded_||view_epoch_!=surface){
        seeded_=true;view_epoch_=surface;
        pos_=ImGui::IsMousePosValid(&io.MousePos)?io.MousePos:ImVec2(view->Pos.x+view->Size.x*.5f,view->Pos.y+view->Size.y*.5f);
      }
      const float scale=std::clamp(view->Size.y/720.f,.5f,4.f);
      pos_.x=std::clamp(pos_.x+event.x*scale,view->Pos.x,view->Pos.x+view->Size.x-1);
      pos_.y=std::clamp(pos_.y+event.y*scale,view->Pos.y,view->Pos.y+view->Size.y-1);
      io.AddMousePosEvent(pos_.x,pos_.y);recent_until_=ImGui::GetTime()+2.;
      if(event.click==Edge::down||event.click==Edge::up){down_=event.click==Edge::down;io.AddMouseButtonEvent(0,down_);}
    });
    else if(!eligible)Cancel(io);
    last_device_=id;
    if(eligible&&seeded_&&ImGui::GetTime()<recent_until_){
      // Draw a local pointer only; never warp the OS cursor or inject a system-wide mouse click.
      auto* dl=ImGui::GetForegroundDrawList();const ImVec2 a=pos_,b{a.x+4,a.y+19},c{a.x+8,a.y+12},d{a.x+18,a.y+10};
      dl->AddTriangleFilled(a,b,d,IM_COL32(255,255,255,245));dl->AddTriangle(a,b,d,IM_COL32(0,0,0,220),1.5f);
    }
  }
  void Cancel(ImGuiIO& io){if(down_){io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);io.AddMouseButtonEvent(0,false);down_=false;}seeded_=false;recent_until_=0;}
 private:
  recomp::steam_pad::SdlTrackpad pad_;
  recomp::steam_pad::TopologyProbe probe_;
  SDL_JoystickID last_device_=0;
  recomp::steam_pad::PointerScope scope_;
  ImVec2 pos_{},last_mouse_{};
  uint64_t view_epoch_{};
  double recent_until_{};
  bool seeded_{},down_{},observed_mouse_{};
};
inline std::unique_ptr<PointerController>& Instance(){static std::unique_ptr<PointerController> p;return p;}
inline void Frame(ImGuiIO& io,recomp::steam_pad::Surface lane,uint64_t title,uint64_t scene,uint64_t page,uint64_t modal,bool focus,bool allowed){
  auto& p=Instance();if(!p)p=std::make_unique<PointerController>();p->Frame(io,lane,title,scene,page,modal,focus,allowed);
}
inline void Shutdown(){if(auto& p=Instance();p){if(ImGui::GetCurrentContext())p->Cancel(ImGui::GetIO());p.reset();}}
}
