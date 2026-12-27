#pragma once
#include "uno_wii_imgui.h"
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_timer.h>
#include <string_view>

namespace uno::wii {
struct Sample {
    Frame frame;
    Uint64 timestamp_ns{};
    SDL_JoystickID device{};
    bool captured_a{};
};
inline std::optional<Sample> ReadReport(SDL_Gamepad* gamepad, Uint64 now) {
    if (!gamepad || SDL_GetGamepadVendor(gamepad)!=0x057e) return {};
    const auto product=SDL_GetGamepadProduct(gamepad);
    if (product!=0x0306 && product!=0x0330) return {};
    const auto props=SDL_GetJoystickProperties(SDL_GetGamepadJoystick(gamepad));
    if (!props || !SDL_LockProperties(props)) return {};
    std::array<std::uint8_t,16> packet{};
    const auto ns=SDL_GetNumberProperty(props,"uno.wii.ir.timestamp.ns",0);
    const auto* raw=SDL_GetStringProperty(props,"uno.wii.ir.report.v1","");
    const std::string_view text(raw);
    const auto hex=[](char c)->int {
        if(c>='0' && c<='9') return c-'0';
        if(c>='a' && c<='f') return c-'a'+10;
        return -1;
    };
    bool okay=ns>0 && static_cast<Uint64>(ns)<=now &&
              now-static_cast<Uint64>(ns)<120000000 && text.size()==packet.size()*2;
    for(std::size_t i=0;okay && i<packet.size();++i) {
        const int a=hex(text[i*2]),b=hex(text[i*2+1]);
        okay=a>=0 && b>=0;
        if(okay) packet[i]=static_cast<std::uint8_t>((a<<4)|b);
    }
    const bool captured_a=SDL_GetBooleanProperty(props,"uno.wii.ir.captured_a",false);
    if (okay) SDL_SetNumberProperty(props,"uno.wii.ir.consumer_until.ns",static_cast<Sint64>(now+120000000));
    SDL_UnlockProperties(props);
    if (!okay) return {};
    const auto f=Decode(packet);
    if(!f) return {};
    return Sample{*f, static_cast<Uint64>(ns), SDL_GetGamepadID(gamepad), captured_a};
}

// The caller provides its actual player-0 SDL gamepad, not an enumerated
// first device. Compile and call from the same SDL instance that owns it.
class ImGuiPointer {
  public:
    Tick Feed(ImGuiIO& io, const ImGuiViewport& view, SDL_Gamepad* primary,
              bool window_focused, bool pointer_enabled) {
        const auto sample=window_focused && pointer_enabled ?
            ReadReport(primary,SDL_GetTicksNS()):std::nullopt;
        if (!sample) {
            device_=0;
            now_=state_.Clear();
        } else {
            if (device_!=sample->device) {
                QueuePointer(io,view,state_.Clear());
                device_=sample->device;
            }
            now_=state_.Update(sample->frame, true, sample->captured_a);
        }
        QueuePointer(io,view,now_);
        return now_;
    }
    void Draw(const ImGuiViewport& view) const {
        if (now_.aim) DrawGlove(*ImGui::GetForegroundDrawList(),
                ScreenPosition(view,now_.aim->position), std::clamp(view.Size.y/480.0f,1.0f,2.5f),
                now_.aim->roll);
    }
    bool Calibrate(Point upper_left,Point lower_right) {
        const Calibration next{upper_left,lower_right};
        if (!next.valid()) return false;
        state_.calibration=next;
        return true;
    }
  private:
    PointerState state_;
    SDL_JoystickID device_{};
    Tick now_;
};
}

