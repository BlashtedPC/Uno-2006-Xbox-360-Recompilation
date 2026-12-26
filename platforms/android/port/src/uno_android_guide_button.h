#pragma once
#include <algorithm>
#include <cfloat>
#include "imgui.h"
#include <SDL3/SDL.h>
#include "uno_android_imports.h"

namespace uno::android_ui {
inline int ExternalInputMask() {
  return int(SDL_GetNumberProperty(SDL_GetGlobalProperties(), "uno.android.external_input", 0));
}
inline bool TouchControlsEnabled() { return ExternalInputMask() == 0; }
// UI thread only. Translate SDL safe-area window points to the ImGui viewport
// so the buttons stay clear of display cutouts and system gesture areas.
struct GuideBox { ImVec2 lo,hi; float scale; };
// The second top-screen row under Close Guide is distinct from the reserved
// lower-left talk region (slot 2).
inline constexpr int BackTouchRow(int close_row) { return close_row == 1 ? 3 : 1; }
inline GuideBox GuideTouchBox(const ImGuiViewport& vp,int row=0) {
  const float scale=std::clamp(std::min(vp.WorkSize.x/960.0f,
                                      vp.WorkSize.y/540.0f),0.72f,3.0f);
  const float pad=12*scale;
  ImVec2 origin=vp.WorkPos;
  ImVec2 end{vp.WorkPos.x+vp.WorkSize.x,vp.WorkPos.y+vp.WorkSize.y};
  if (auto* window=SDL_GetKeyboardFocus()) {
    SDL_Rect safe{};
    int w=0,h=0;
    if (SDL_GetWindowSize(window,&w,&h) && w>0 && h>0 && SDL_GetWindowSafeArea(window,&safe)
        && safe.x>=0 && safe.x<w && safe.y>=0 && safe.y<h) {
      origin.x=std::max(origin.x,vp.Pos.x+vp.Size.x*float(safe.x)/float(w));
      float top=float(safe.y)/float(h);
#if defined(UNO_ANDROID_PORT)
      if (const float cutout=TopCutoutFraction(); row!=2 && cutout>=0.0f && cutout<=0.5f) top=cutout;
#endif
      origin.y=std::max(origin.y,vp.Pos.y+vp.Size.y*top);
      if (safe.w>0 && safe.h>0) {
        end.x=std::min(end.x,vp.Pos.x+vp.Size.x*std::clamp(float(safe.x+safe.w)/w,0.0f,1.0f));
        end.y=std::min(end.y,vp.Pos.y+vp.Size.y*std::clamp(float(safe.y+safe.h)/h,0.0f,1.0f));
      }
    }
  }
  if (row==2) {  // Push-to-talk: thumb reach, below the stock match prompts.
    const float left=origin.x+pad;
    const float width=std::min(112*scale,std::max(0.0f,end.x-pad-left));
    const float bottom=std::max(origin.y+pad+40*scale,end.y-20*scale);
    return {{left,bottom-40*scale},{left+width,bottom},scale};
  }
  const int top_row = row == 3 ? 2 : row;
  const ImVec2 a(origin.x+pad,origin.y+3.0f*scale+top_row*44.0f*scale);
  const ImVec2 b(a.x+156*scale,a.y+40*scale);
  return {a,b,scale};
}
inline bool GuideTouchHit(const ImGuiViewport& vp,int row=0) {
  if (!TouchControlsEnabled() || vp.WorkSize.x<300 || vp.WorkSize.y<180) return false;
  const auto box=GuideTouchBox(vp,row);
  return ImGui::IsMouseHoveringRect(box.lo,box.hi,false);
}
inline bool DrawGuideTouchButton(ImDrawList* dl,const ImGuiViewport& vp,const char* label,int row=0) {
  if (!TouchControlsEnabled() || vp.WorkSize.x<300 || vp.WorkSize.y<180) return false;
  const auto [a,b,scale]=GuideTouchBox(vp,row);
  const bool hover=GuideTouchHit(vp,row);
  dl->AddRectFilled(a,b,hover?IM_COL32(45,62,68,250):IM_COL32(22,32,37,229),8*scale);
  dl->AddRect(a,b,IM_COL32(231,215,154,255),8*scale);
  float font_size=15*scale;
  auto size=ImGui::GetFont()->CalcTextSizeA(font_size,FLT_MAX,0,label);
  const float text_width=b.x-a.x-16*scale;
  if (size.x>text_width) {
    font_size*=text_width/size.x;
    size=ImGui::GetFont()->CalcTextSizeA(font_size,FLT_MAX,0,label);
  }
  dl->AddText(ImGui::GetFont(),font_size,
              ImVec2(a.x+(b.x-a.x-size.x)*.5f,a.y+(b.y-a.y-size.y)*.5f),
              IM_COL32(255,245,220,255),label);
  return hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}
}

