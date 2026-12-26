from pathlib import Path
import shutil
root=Path('private-deps/rexglue-src')
def edit(name,old,new):
    f=root/name
    s=f.read_text(encoding='utf8')
    if s.count(old)!=1: raise RuntimeError('Unexpected SDK baseline: '+name)
    f.write_text(s.replace(old,new),encoding='utf8',newline='\n')
shutil.copyfile("private-runtime/surface_android.h",root/"include/rex/ui/surface_android.h")
edit("src/ui/CMakeLists.txt","        surface_mac.cpp\n    )\nelse()","        surface_mac.cpp\n    )\nelseif(ANDROID)\n    set(REXUI_PLATFORM_SOURCES)\nelse()")
edit("src/ui/CMakeLists.txt","if(UNIX AND NOT APPLE)\n    find_package(PkgConfig REQUIRED)",
'''if(ANDROID)
    target_link_libraries(rexui PUBLIC android)
elseif(UNIX AND NOT APPLE)
    find_package(PkgConfig REQUIRED)''')
edit("thirdparty/CMakeLists.txt","if(UNIX AND NOT APPLE)\n    set(SDL_X11","if(UNIX AND NOT APPLE AND NOT ANDROID)\n    set(SDL_X11")
h="include/rex/ui/window_sdl.h"
edit(h,"  void HandlePaintEvent();","""  void HandlePaintEvent();
#if defined(__ANDROID__)
  void SetAndroidSurfaceActive(bool active);
#endif""")
edit(h,"  SDL_Window* sdl_window_ = nullptr;","""#if defined(__ANDROID__)
  bool android_surface_active_=true;
  void RefreshAndroidSurface();
  void* android_last_surface_=nullptr;
#endif
  SDL_Window* sdl_window_ = nullptr;""")
w="src/ui/window_sdl.cpp"
edit(w,"#include <rex/ui/surface_mac.h>\n#else","#include <rex/ui/surface_mac.h>\n#elif REX_PLATFORM_ANDROID\n#include <rex/ui/surface_android.h>\n#else")
edit(w,"  SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;",
'''  SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
#if REX_PLATFORM_ANDROID
  flags |= SDL_WINDOW_VULKAN;
#endif''')
edit(w,"#else\n  SDL_PropertiesID props = SDL_GetWindowProperties(sdl_window_);\n  if (allowed_types & Surface::kTypeFlag_WaylandSurface)",
'''#elif REX_PLATFORM_ANDROID
  if (android_surface_active_ && (allowed_types & Surface::kTypeFlag_AndroidNativeWindow)) {
    const auto props=SDL_GetWindowProperties(sdl_window_);
    if (!SDL_LockProperties(props)) return nullptr;
    auto* native=static_cast<ANativeWindow*>(
        SDL_GetPointerProperty(props,SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER,nullptr));
    if (native) ANativeWindow_acquire(native);
    SDL_UnlockProperties(props);
    android_last_surface_=native;
    if (native) return std::make_unique<AndroidNativeWindowSurface>(native);
  }
#else
  SDL_PropertiesID props = SDL_GetWindowProperties(sdl_window_);
  if (allowed_types & Surface::kTypeFlag_WaylandSurface)''')
edit(w,"void WindowSDL::HandlePaintEvent() {\n  paint_pending_.store(false, std::memory_order_release);\n  OnPaint();",
'''#if REX_PLATFORM_ANDROID
void WindowSDL::SetAndroidSurfaceActive(bool active) {
  android_surface_active_=active;
  if (!active) {
    android_last_surface_=nullptr;
    OnSurfaceChanged(false);
    return;
  }
  RefreshAndroidSurface();
  RequestPaintImpl();
}

void WindowSDL::RefreshAndroidSurface() {
  if (!sdl_window_ || !android_surface_active_) return;
  const auto props=SDL_GetWindowProperties(sdl_window_);
  void* current=SDL_GetPointerProperty(props,SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER,nullptr);
  if (current!=android_last_surface_ || (current && !HasSurface())) {
    android_last_surface_=current;
    OnSurfaceChanged(current!=nullptr);
  }
}
#endif

void WindowSDL::HandlePaintEvent() {
  paint_pending_.store(false, std::memory_order_release);
#if REX_PLATFORM_ANDROID
  RefreshAndroidSurface();
#endif
  OnPaint();''')
edit("src/ui/windowed_app_context_sdl.cpp","  if (event.type == SDL_EVENT_FINGER_DOWN || event.type == SDL_EVENT_FINGER_MOTION ||",
'''  if (event.type == SDL_EVENT_WILL_ENTER_BACKGROUND || event.type == SDL_EVENT_DID_ENTER_FOREGROUND) {
    std::vector<SDL_WindowID> ids;
    for (const auto& item:windows_) ids.push_back(item.first);
    for (const auto id:ids) {
      if (auto* window=GetWindow(id))
        window->SetAndroidSurfaceActive(event.type==SDL_EVENT_DID_ENTER_FOREGROUND);
    }
  }
  if (event.type == SDL_EVENT_FINGER_DOWN || event.type == SDL_EVENT_FINGER_MOTION ||''')
# The pinned SDL sets the window pointer on creation; clear it before
# releasing the Java-owned reference, synchronizing with the reader above.
edit("thirdparty/sdl3/src/core/android/SDL_android.c",
'''        if (data->native_window) {
            ANativeWindow_release(data->native_window);
            data->native_window = NULL;
        }

        // GL Context handling is done in the event loop''',
'''        if (data->native_window) {
            SDL_ClearProperty(SDL_GetWindowProperties(Android_Window),
                              SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER);
            ANativeWindow_release(data->native_window);
            data->native_window = NULL;
        }

        // GL Context handling is done in the event loop''')

