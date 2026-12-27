#pragma once
#include <algorithm>
#include <cfloat>
#include "imgui.h"
#include <SDL3/SDL.h>
#include "uno_android_imports.h"
#include "uno_android_hud_insets.h"

namespace uno::android_ui {
inline int ExternalInputMask() {
  return int(SDL_GetNumberProperty(SDL_GetGlobalProperties(), "uno.android.external_input", 0));
}
inline bool TouchControlsEnabled() { return ExternalInputMask() == 0; }
// UI thread only. Translate SDL safe-area window points to the ImGui viewport
// so the buttons stay clear of display cutouts and system gesture areas.
struct GuideBox { ImVec2 lo,hi; float scale; };
struct GuidePlacement {
  bool main_menu=false;
  float left_floor=-FLT_MAX;
  float first_row_floor=-FLT_MAX;
};
// The second top-screen row under Close Guide is distinct from the reserved
// lower-left talk region (slot 2).
inline constexpr int BackTouchRow(int close_row) { return close_row == 1 ? 3 : 1; }
inline GuideBox GuideTouchBox(const ImGuiViewport& vp,int row=0,GuidePlacement placement={}) {
  const float scale=std::clamp(std::min(vp.WorkSize.x/960.0f,
                                      vp.WorkSize.y/540.0f),0.72f,3.0f);
  const float pad=12*scale;
  ImVec2 origin=vp.WorkPos;
  ImVec2 end{vp.WorkPos.x+vp.WorkSize.x,vp.WorkPos.y+vp.WorkSize.y};
#if defined(UNO_ANDROID_PORT)
  // Publish on Java's UI thread; normalized snapshot includes mandatory
  // gestures and physical cutouts. Never infer "no insets" from no snapshot.
  const auto packed=uno::android_hud::insets.load(std::memory_order_acquire);
  const bool known=uno::android_hud::Known(packed);
#endif
  if (auto* window=SDL_GetKeyboardFocus()) {
    SDL_Rect safe{};
    int w=0,h=0;
    if (SDL_GetWindowSize(window,&w,&h) && w>0 && h>0 && SDL_GetWindowSafeArea(window,&safe)
        && safe.x>=0 && safe.x<w && safe.y>=0 && safe.y<h) {
      origin.x=std::max(origin.x,vp.Pos.x+vp.Size.x*float(safe.x)/float(w));
      float top=float(safe.y)/float(h);
#if defined(UNO_ANDROID_PORT)
      // The separate published top inset below protects mandatory gestures.
      // If no reliable publication exists, retain SDL's conservative area.
      if (const float cutout=TopCutoutFraction(); known && row!=2 && cutout>=0.0f && cutout<=0.5f) top=cutout;
#endif
      origin.y=std::max(origin.y,vp.Pos.y+vp.Size.y*top);
      if (safe.w>0 && safe.h>0) {
        end.x=std::min(end.x,vp.Pos.x+vp.Size.x*std::clamp(float(safe.x+safe.w)/w,0.0f,1.0f));
        end.y=std::min(end.y,vp.Pos.y+vp.Size.y*std::clamp(float(safe.y+safe.h)/h,0.0f,1.0f));
      }
    }
  }
#if defined(UNO_ANDROID_PORT)
  const float guard=std::max(0.f,std::min(vp.Size.x,vp.Size.y)*.055f);
  const auto content=uno::android_hud::ContentInsets(vp.Size.x,vp.Size.y,
      uno::android_hud::Resolve(packed,vp.Size.x,vp.Size.y,guard));
  const auto guest=uno::android_hud::ContentInsets(vp.Size.x,vp.Size.y,{});
  const auto published=uno::android_hud::Resolve(packed,vp.Size.x,vp.Size.y,0.f);
  // In a pillarboxed image the left/right edges are already away from the
  // physical rounded corners. Only remove the synthetic top guard for known
  // OS geometry, and never remove the published gesture/cutout top inset.
  const bool pillar_clears_corners=guest[0]>=guard&&guest[2]>=guard;
  const float top_inset=(known&&row!=2&&pillar_clears_corners)
      ? std::max(guest[1],published[1]) : content[1];
  origin.x=std::max(origin.x,vp.Pos.x+content[0]);
  origin.y=std::max(origin.y,vp.Pos.y+top_inset);
  end.x=std::min(end.x,vp.Pos.x+vp.Size.x-content[2]);
  end.y=std::min(end.y,vp.Pos.y+vp.Size.y-content[3]);
#endif
  if (row==2) {  // Push-to-talk: thumb reach, below the stock match prompts.
    const float left=origin.x+pad;
    const float width=std::min(112*scale,std::max(0.0f,end.x-pad-left));
    const float bottom=std::max(origin.y+pad+40*scale,end.y-20*scale);
#if defined(UNO_ANDROID_PORT)
    if(width<=0.f || bottom>end.y-pad) return {{0,0},{0,0},0.f};
#endif
    return {{left,bottom-40*scale},{left+width,bottom},scale};
  }
  const int top_row = row == 3 ? 2 : row;
#if defined(UNO_ANDROID_PORT)
  // Main menu aligns with the ticker's left edge and starts directly below
  // its row; match controls have no ticker reservation and use the true
  // content-safe top-left. Actual gesture/cutout insets take precedence.
  const float left=std::max(origin.x+4.8f*scale,placement.left_floor);
  const float first_y=std::max(origin.y+2.0f*scale,placement.first_row_floor);
  const ImVec2 a(left,first_y+top_row*44.0f*scale);
  const ImVec2 b(a.x+(placement.main_menu?150.f:156.f)*scale,a.y+40*scale);
#else
  const ImVec2 a(origin.x+pad,origin.y+3.0f*scale+top_row*44.0f*scale);
  const ImVec2 b(a.x+156*scale,a.y+40*scale);
#endif
#if defined(UNO_ANDROID_PORT)
  if(b.x>end.x-pad||b.y>end.y-pad) return {{0,0},{0,0},0.f};
#endif
  return {a,b,scale};
}
inline bool GuideTouchHit(const ImGuiViewport& vp,int row=0,GuidePlacement placement={}) {
  if (!TouchControlsEnabled() || vp.WorkSize.x<300 || vp.WorkSize.y<180) return false;
  const auto box=GuideTouchBox(vp,row,placement);
  return box.scale>0.f && ImGui::IsMouseHoveringRect(box.lo,box.hi,false);
}
inline bool DrawGuideTouchButton(ImDrawList* dl,const ImGuiViewport& vp,const char* label,int row=0,GuidePlacement placement={}) {
  if (!TouchControlsEnabled() || vp.WorkSize.x<300 || vp.WorkSize.y<180) return false;
  const auto [a,b,scale]=GuideTouchBox(vp,row,placement);
  if(scale<=0.f) return false;
  const bool hover=ImGui::IsMouseHoveringRect(a,b,false);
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

