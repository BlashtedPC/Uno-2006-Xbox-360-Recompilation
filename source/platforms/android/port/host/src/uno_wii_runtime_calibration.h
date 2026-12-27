#pragma once
#include "uno_wii_calibration.h"
#include "uno_wii_runtime_gate.h"
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_hints.h>
#include <atomic>
#include <mutex>

namespace uno::wii::runtime {
inline constexpr unsigned kCalibrating=32;
inline std::mutex calibration_requests_mutex;
inline std::atomic<bool> pending_calibration{};

inline bool RequestCalibration(const char*) noexcept {
    try {
        std::lock_guard lock(calibration_requests_mutex);
        pending_calibration=true;
        return true;
    } catch(...) { return false; }
}
enum class WizardPhase { kIdle,kSetup,kDrain };
struct Wizard {
    WizardPhase phase{WizardPhase::kIdle};
    TwoPointSetup setup;
    std::filesystem::path save_path;
    SDL_JoystickID device{};
    Uint64 last_seen{},drain_started{};
    bool rejected{},saved{},cancelled{},previous_cancel{true},offer_once{},read_profile{};
    void Finish(bool cancelled_,Uint64 now) {
        drain_started=now;
        cancelled=cancelled_;
        phase=WizardPhase::kDrain;
    }
};
inline Wizard& CurrentWizard() {
    static thread_local Wizard wizard;
    return wizard;
}
inline std::filesystem::path DefaultCalibrationFile() {
    if(const auto* path=SDL_GetHint("UNO_WII_CALIBRATION_STORE");path&&*path){
        const auto scoped=std::filesystem::u8path(path);
        if(scoped.is_absolute())return scoped/kCalibrationName;
    }
    char* s=SDL_GetPrefPath("Blashted","UNO Recomp");
    if(!s) return {};
    const auto result = std::filesystem::u8path(s);
    SDL_free(s);
    if (!result.is_absolute()) return {};
    return result / kCalibrationName;
}
inline void LoadDefaultCalibration(Wizard& w, ImGuiPointer& cursor) {
    w.read_profile=true;
    w.save_path=DefaultCalibrationFile();
    if(const auto c=LoadCalibration(w.save_path)) {
        cursor.Calibrate(c->top_left,c->bottom_right);
        w.offer_once=true;
    }
}
inline bool ProcessCalibration(Wizard& w, ImGuiPointer& cursor, SDL_Gamepad* remote,
                               const std::optional<Sample>& sample, uint32_t buttons, Uint64 now) {
    if(!w.read_profile) LoadDefaultCalibration(w,cursor);
    const auto id=remote?SDL_GetGamepadID(remote):0;
    if (w.phase==WizardPhase::kIdle && id) {
        bool request=false;
        {
            std::lock_guard lock(calibration_requests_mutex);
            if(pending_calibration.load(std::memory_order_acquire)) {
                request=true;
                pending_calibration=false;
            }
        }
        const bool setup_for_first_use=sample && Aim(sample->frame) && !w.offer_once &&
            SDL_GetHintBoolean("UNO_WII_CALIBRATION_PROMPT",true);
        if(request || setup_for_first_use) {
            /* Default store is per Android/Linux/Windows user, not per game copy. */
            w.setup={};
            w.phase=WizardPhase::kSetup;
            w.device=id;
            w.last_seen=now;
            w.saved=w.cancelled=w.rejected=false;
            w.previous_cancel=true;
            w.offer_once=true;
            neutralized_remote.store(id,std::memory_order_release);
        }
    }
    if (w.phase==WizardPhase::kIdle) return false;
    if (id==w.device && sample) w.last_seen=now;
    if (w.phase==WizardPhase::kSetup) {
        const bool cancel=(buttons & (1u << SDL_GAMEPAD_BUTTON_EAST)) ||
                          (sample && sample->frame.home);
        if ((cancel && !w.previous_cancel) || now-w.last_seen>15000000000ull)
            w.Finish(true,SDL_GetTicksNS());
        w.previous_cancel=cancel;
        if (w.phase==WizardPhase::kSetup) {
            const auto update=w.setup.Feed(id==w.device && sample ?std::optional(sample->frame):std::nullopt);
            if(update.rejected) w.rejected=true;
            if(update.completed) {
                cursor.Calibrate(update.completed->top_left,update.completed->bottom_right);
                w.saved=StoreCalibration(w.save_path,*update.completed);
                w.Finish(false,now);
            }
        }
    }
    if (w.phase==WizardPhase::kDrain && now>=w.drain_started+1000000000ull && ((sample && id==w.device && !sample->frame.a && !buttons) ||
         now-w.last_seen>16000000000ull)) {
        // Let the draw code show the final outcome for at least one frame,
        // then restore controllers only after physical release.
        neutralized_remote.store(0,std::memory_order_release);
        w.phase=WizardPhase::kIdle;
    }
    return true;
}
inline void RenderCalibration(Wizard& w) {
    if (w.phase==WizardPhase::kIdle) return;
    const auto* vp=ImGui::GetMainViewport();
    auto* draw=ImGui::GetForegroundDrawList();
    draw->AddRectFilled(vp->Pos,{vp->Pos.x+vp->Size.x,vp->Pos.y+vp->Size.y},IM_COL32(4,9,16,235));
    const float cy=vp->Pos.y+vp->Size.y*.48f;
    const auto centered=[&](const char* text,float y,ImU32 color) {
        auto sz=ImGui::CalcTextSize(text);
        draw->AddText({vp->Pos.x+(vp->Size.x-sz.x)*.5f,y},color,text);
    };
    const ImU32 white=IM_COL32(255,255,255,255), blue=IM_COL32(130,220,255,255);
    centered("Calibrate Wii Pointer",cy-54.f,white);
    if (w.phase==WizardPhase::kSetup) {
        const bool upper=w.setup.stage()==CalibrationStage::kTopLeft;
        const float corner=upper?kCalibrationInset:1-kCalibrationInset;
        const ImVec2 target{vp->Pos.x+vp->Size.x*corner,vp->Pos.y+vp->Size.y*corner};
        draw->AddCircle(target,17.f,blue,32,2.f);
        draw->AddLine({target.x-22,target.y},{target.x+22,target.y},blue,2.f);
        draw->AddLine({target.x,target.y-22},{target.x,target.y+22},blue,2.f);
        centered(upper?"1 of 2: Point at the upper-left target and press A." :
                         "2 of 2: Point at the lower-right target and press A.",cy,white);
        centered(w.setup.has_aim()?"Keep the remote upright. Press B or Home to cancel." :
                                   "Point toward the screen with the powered sensor bar in view.",cy+25,blue);
        if (w.rejected) centered("Those points were too close or reversed. Try both corners again.",cy+51,white);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape,false)) w.Finish(true,SDL_GetTicksNS());
    } else {
        centered(w.cancelled?"Calibration cancelled.":w.saved?"Wii Pointer calibration saved.":
                 "Calibration applied for this session. The settings could not be saved.",cy,white);
        centered("Release the Wii Remote buttons to continue.",cy+25,blue);
    }
}
}

