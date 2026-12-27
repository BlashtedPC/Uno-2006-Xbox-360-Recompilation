from pathlib import Path
import shutil

root=Path('private-deps/rexglue-src')
def edit(name,old,new):
    f=root/name
    text=f.read_text(encoding='utf-8')
    if text.count(old)!=1: raise RuntimeError('Unexpected SDK baseline: '+name)
    f.write_text(text.replace(old,new),encoding='utf-8',newline='\n')
shutil.copyfile("private-runtime/uno_android_touch.h",root/"include/rex/ui/uno_android_touch.h")
h="include/rex/ui/windowed_app_context_sdl.h"
edit(h,"#include <rex/ui/windowed_app_context.h>",'''#include <rex/ui/windowed_app_context.h>
#if defined(__ANDROID__)
#include <rex/ui/uno_android_touch.h>
#endif''')
edit(h,"  std::unordered_map<SDL_WindowID, WindowSDL*> windows_;",'''  std::unordered_map<SDL_WindowID, WindowSDL*> windows_;
#if defined(__ANDROID__)
  // Only the UNO app's foreground SDL window receives touch.
  UnoAndroidTouch touch_;
  UnoAndroidTouchPulse pulse_;
  SDL_WindowID touch_window_=0;
  void RouteTouch(const SDL_TouchFingerEvent&);
  void EmitTouchPulse(const UnoAndroidTouchPulse::Event&);
  void ResetTouch();
#endif''')
f="src/ui/windowed_app_context_sdl.cpp"
edit(f,"  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {",'''#if REX_PLATFORM_ANDROID
  // Route real touch once, while retaining real mouse and controller support.
  SDL_SetHintWithPriority(SDL_HINT_TOUCH_MOUSE_EVENTS, "0", SDL_HINT_OVERRIDE);
  SDL_SetHintWithPriority(SDL_HINT_MOUSE_TOUCH_EVENTS, "0", SDL_HINT_OVERRIDE);
#endif
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {''')
edit(f,"    if (!SDL_WaitEvent(&event)) {", """#if REX_PLATFORM_ANDROID
    if (pulse_.Busy()) {
      if (SDL_WaitEventTimeout(&event, 10)) ProcessEvent(event);
      if (const auto action=pulse_.Tick(SDL_GetTicks())) EmitTouchPulse(*action);
      continue;
    }
#endif
    if (!SDL_WaitEvent(&event)) {""")
edit(f,"  if (event.type >= SDL_EVENT_WINDOW_FIRST",'''#if REX_PLATFORM_ANDROID
  if (event.type == SDL_EVENT_WILL_ENTER_BACKGROUND ||
      event.type == SDL_EVENT_DID_ENTER_BACKGROUND ||
      ((event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_WINDOW_RESIZED ||
        event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || event.type == SDL_EVENT_WINDOW_HIDDEN ||
        event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) && event.window.windowID == touch_window_)) {
    ResetTouch();
  }
  if (event.type == SDL_EVENT_FINGER_DOWN || event.type == SDL_EVENT_FINGER_MOTION ||
      event.type == SDL_EVENT_FINGER_UP || event.type == SDL_EVENT_FINGER_CANCELED) {
    RouteTouch(event.tfinger);
    return;
  }
  if ((event.type == SDL_EVENT_MOUSE_MOTION && event.motion.which == SDL_TOUCH_MOUSEID) ||
      ((event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
       event.button.which == SDL_TOUCH_MOUSEID) ||
      (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.which == SDL_TOUCH_MOUSEID)) return;
#endif
  if (event.type >= SDL_EVENT_WINDOW_FIRST''')
edit(f,"bool SDLCALL SDLWindowedAppContext::WatchEvent",'''#if REX_PLATFORM_ANDROID
void SDLWindowedAppContext::RouteTouch(const SDL_TouchFingerEvent& e) {
  // SDL uses window-relative normalized positions. Pass window points to the
  // existing mouse path; HandleMouseEvent applies drawable density once.
  if (e.touchID == SDL_MOUSE_TOUCHID) return;
  auto id=e.windowID;
  if (!id && windows_.size()==1) id=windows_.begin()->first;
  auto* window=GetWindow(id);
  auto* native=SDL_GetWindowFromID(id);
  int w=0,h=0;
  if (!window || !native || !(SDL_GetWindowFlags(native)&SDL_WINDOW_INPUT_FOCUS) ||
      !SDL_GetWindowSize(native,&w,&h)) return;
  using Phase=UnoAndroidTouch::Phase;
  const auto phase=e.type==SDL_EVENT_FINGER_DOWN ? Phase::kDown
      : e.type==SDL_EVENT_FINGER_MOTION ? Phase::kMove
      : e.type==SDL_EVENT_FINGER_UP ? Phase::kUp : Phase::kCancel;
  if (id!=touch_window_) {
    ResetTouch();
    touch_window_=id;
  }
  const auto tap=touch_.Feed(phase,e.touchID,e.fingerID,e.x,e.y,w,h);
  if (tap) {
    if (const auto action=pulse_.Queue(*tap,SDL_GetTicks())) EmitTouchPulse(*action);
  }
}

void SDLWindowedAppContext::ResetTouch() {
  touch_.Reset();
  if (const auto release=pulse_.Cancel()) EmitTouchPulse(*release);
  touch_window_=0;
}

void SDLWindowedAppContext::EmitTouchPulse(const UnoAndroidTouchPulse::Event& action) {
  const auto id=touch_window_;
  auto* window=GetWindow(id);
  if (!window) return;
  // Use the existing touch listener in ImGui (which updates the same
  // hit-testing position as mouse clicks). Do not synthesize a bindable
  // physical LButton, which could confirm a second guest action.
  window->HandleUnoTouchPulse(action.down,action.point.x,action.point.y);
}
#endif

bool SDLCALL SDLWindowedAppContext::WatchEvent''')


h="include/rex/ui/window_sdl.h"
edit(h,"  void HandlePaintEvent();", """  void HandlePaintEvent();
#if defined(__ANDROID__)
  void HandleUnoTouchPulse(bool down,float x,float y);
#endif""")
f="src/ui/window_sdl.cpp"
edit(f,"void WindowSDL::HandleMouseEvent(SDL_Event& event) {", """#if REX_PLATFORM_ANDROID
void WindowSDL::HandleUnoTouchPulse(bool down,float x,float y) {
  constexpr uint32_t kPrimaryTouch=1;
  const float density=GetPixelDensity();
  WindowDestructionReceiver receiver(this);
  TouchEvent e(this,kPrimaryTouch,down ? TouchEvent::Action::kDown : TouchEvent::Action::kUp,
               x*density,y*density);
  OnTouchEvent(e,receiver);
}
#endif

void WindowSDL::HandleMouseEvent(SDL_Event& event) {""")
