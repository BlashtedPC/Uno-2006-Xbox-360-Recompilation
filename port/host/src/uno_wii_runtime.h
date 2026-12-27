#pragma once
#include "uno_wii_sdl_imgui.h"
#include "uno_wii_runtime_calibration.h"
#include "steam_topology_probe.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_stdinc.h>
#include <atomic>
#include <charconv>
#include <cfloat>

namespace uno::wii::runtime {
inline std::atomic<unsigned> active_flags{};
inline constexpr unsigned kRemote=1, kNunchuk=2, kPointer=4, kRecentActivity=8, kPointerThisFrame=16;
inline bool Enabled() { return SDL_GetHintBoolean("UNO_WII_EXPERIMENTAL",false); }
inline void ConfigureSDL() {
    if (!Enabled()) return;
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_WII,"1");
    SDL_SetHint("UNO_WII_BUTTON_ORDER","1");
    SDL_SetHint("UNO_WII_IR","1");
}
class RemoteTopology {
 public:
    ~RemoteTopology(){if(watching_)SDL_RemoveEventWatch(&Watch,this);}
    SDL_JoystickID Candidate(bool focused){
      if(!watching_)watching_=SDL_AddEventWatch(&Watch,this);
      return static_cast<SDL_JoystickID>(probe_.Get(focused&&watching_,SDL_GetTicksNS(),epoch_.load(std::memory_order_acquire),[]()->uint32_t{
        if(!SDL_WasInit(SDL_INIT_GAMEPAD))return 0;
        int count=0;auto* ids=SDL_GetGamepads(&count);SDL_JoystickID id=0;
        if(ids&&count==1&&!SDL_IsJoystickVirtual(ids[0])&&SDL_GetGamepadVendorForID(ids[0])==0x057e){
          const auto pid=SDL_GetGamepadProductForID(ids[0]);if(pid==0x0306||pid==0x0330)id=ids[0];
        }
        SDL_free(ids);return id;
      }));
    }
 private:
    static bool SDLCALL Watch(void* userdata,SDL_Event* e){
      if(e->type==SDL_EVENT_GAMEPAD_ADDED||e->type==SDL_EVENT_GAMEPAD_REMOVED||
         e->type==SDL_EVENT_GAMEPAD_REMAPPED||e->type==SDL_EVENT_JOYSTICK_ADDED||e->type==SDL_EVENT_JOYSTICK_REMOVED)
        static_cast<RemoteTopology*>(userdata)->epoch_.fetch_add(1,std::memory_order_release);
      return true;
    }
    recomp::steam_pad::TopologyProbe probe_;
    std::atomic<uint64_t> epoch_{1};
    bool watching_=false;
};
inline SDL_Gamepad* GetSingleRemote(SDL_JoystickID candidate,unsigned& flags) {
    flags=0;
    SDL_Gamepad* pad=candidate?SDL_GetGamepadFromID(candidate):nullptr;
    if (!pad || !SDL_GamepadConnected(pad) || SDL_IsJoystickVirtual(candidate) || SDL_GetGamepadVendor(pad)!=0x057e) return nullptr;
    const auto pid=SDL_GetGamepadProduct(pad);
    if(pid!=0x0306 && pid!=0x0330) return nullptr;
    // Exact pinned HIDAPI GUID encodes extension in byte 15. Avoid describing
    // the Linux, Android, or DolphinBar generic remap as our HIDAPI transport.
    const auto info=SDL_GetJoystickGUID(SDL_GetGamepadJoystick(pad));
    if(info.data[14]!='h' || (info.data[15]!=128 && info.data[15]!=129)) return nullptr;
    flags=kRemote|(info.data[15]==129?kNunchuk:0u);
    return pad;
}
inline ImGuiPointer& State() {
    static thread_local ImGuiPointer cursor;
    return cursor;
}
inline void BeforeNewFrame(ImGuiIO& io,bool focused) {
    if(!Enabled()) return;
    static thread_local bool calibrated=false;
    auto& cursor=State();
    auto& wizard=CurrentWizard();
    if(!wizard.read_profile) LoadDefaultCalibration(wizard,cursor);
    if(!calibrated) {
        calibrated=true;
        if(const auto* value=SDL_GetHint("UNO_WII_CALIBRATION")) {
            const std::string_view input(value);
            std::array<float,4> numbers{};
            auto first=input.data(), last=first+input.size();
            bool valid=true;
            for(std::size_t i=0;i<numbers.size();++i) {
                const auto parsed=std::from_chars(first,last,numbers[i]);
                if(parsed.ec!=std::errc{} || (i+1<numbers.size() ?
                    parsed.ptr>=last || *parsed.ptr!=',' : parsed.ptr!=last)) {
                    valid=false;
                    break;
                }
                first=parsed.ptr+(i+1<numbers.size()?1:0);
            }
            if(valid && cursor.Calibrate({numbers[0],numbers[1]},{numbers[2],numbers[3]}))
                wizard.offer_once=true;
        }
    }
    auto view=*ImGui::GetMainViewport();
    view.Size=io.DisplaySize;
    unsigned flags=0;
    static thread_local SDL_JoystickID selected{};
    static thread_local uint32_t buttons{};
    static thread_local uint32_t revision{};
    static thread_local Uint64 last_activity{};
    static thread_local std::optional<Point> previous_aim{};
    static thread_local RemoteTopology topology;
    const auto candidate=topology.Candidate(focused);
    if(candidate)SDL_LockJoysticks();
    auto* remote=GetSingleRemote(candidate,flags);
    const auto id=remote?SDL_GetGamepadID(remote):0;
    if (selected!=id) {
        selected=id;
        buttons=0;
        last_activity=0;
        previous_aim.reset();
    }
    uint32_t now_buttons=0;
    if(remote) {
        for (int i=0;i<SDL_GAMEPAD_BUTTON_COUNT && i<28;++i)
            if(SDL_GetGamepadButton(remote,static_cast<SDL_GamepadButton>(i)))
                now_buttons|=uint32_t(1)<<i;
        for(int axis=0;axis<2;++axis) {
            const int value=SDL_GetGamepadAxis(remote,static_cast<SDL_GamepadAxis>(axis));
            if(value<-9000) now_buttons|=uint32_t(1)<<(28+2*axis);
            if(value>9000) now_buttons|=uint32_t(1)<<(29+2*axis);
        }
    }
    const bool needs_sample=wizard.phase!=WizardPhase::kIdle || !wizard.offer_once ||
        pending_calibration.load(std::memory_order_acquire);
    const auto sample=needs_sample?ReadReport(remote,SDL_GetTicksNS()):std::nullopt;
    const bool in_setup=ProcessCalibration(wizard,cursor,remote,sample,now_buttons,SDL_GetTicksNS());
    // The separate 0.15 HID module reads a bounded expiry from this same
    // SDL-owned joystick. No cross-DLL static state and no lingering lock.
    if(remote){const auto props=SDL_GetJoystickProperties(SDL_GetGamepadJoystick(remote));
      if(props)SDL_SetNumberProperty(props,"uno.wii.calibration_until.ns",in_setup?static_cast<Sint64>(SDL_GetTicksNS()+150000000):0);}
    const auto tick=cursor.Feed(io,view,remote,focused,!in_setup && remote!=nullptr);
    if (in_setup) io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);
    if(candidate)SDL_UnlockJoysticks();
    bool pointed= tick.mouse_pressed || tick.mouse_released;
    if(tick.aim && (!previous_aim ||
          std::hypot(tick.aim->position.x-previous_aim->x,tick.aim->position.y-previous_aim->y)>.004f)) {
        previous_aim=tick.aim->position;
        pointed=true;
    } else if(!tick.aim) {
        previous_aim.reset();
    }
    const auto now=SDL_GetTicksNS();
    if(pointed || (now_buttons & ~buttons)) {
        ++revision;
        last_activity=now;
    }
    buttons=now_buttons;
    const bool recent=last_activity && now-last_activity<2000000000ull;
    constexpr unsigned kHomeHeld = 0x40u;
    const bool home = (now_buttons & (uint32_t{1} << SDL_GAMEPAD_BUTTON_GUIDE)) != 0;
    active_flags.store(flags|(home && !neutralized_remote.load(std::memory_order_acquire) ? kHomeHeld : 0u)|(tick.aim?kPointer:0u)|(recent?kRecentActivity:0u)|
        (pointed?kPointerThisFrame:0u)|(in_setup?kCalibrating:0u)|(revision<<8),std::memory_order_release);
}
inline void BeforeRender() {
    RenderCalibration(CurrentWizard());
    if(active_flags.load(std::memory_order_acquire)&kPointer)
        State().Draw(*ImGui::GetMainViewport());
}
}

