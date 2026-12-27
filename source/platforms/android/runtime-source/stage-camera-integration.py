from pathlib import Path
root=Path('private-core/port')
def edit(root,name,old,new):
    f=root/name
    s=f.read_text(encoding='utf-8')
    if s.count(old)!=1 and not (old.startswith('extern') and s.count(old)==2): raise RuntimeError('Unexpected baseline: '+name)
    f.write_text(s.replace(old,new,1),encoding='utf-8',newline='\n')

edit(root,"CMakeLists.txt",
    "target_compile_definitions(uno_2006_tu5 PRIVATE UNO_ANDROID_PORT=1)",
    """target_compile_definitions(uno_2006_tu5 PRIVATE UNO_ANDROID_PORT=1 UNO_LINUX_STOCK_SDK=1 UNO_ANDROID_CAPTURE_BRIDGE=1)
    target_sources(uno_2006_tu5 PRIVATE src/uno_linux_camera_bridge.cpp)""")
for name in ("src/uno_2006_tu5_app.h","src/uno_linux_runtime.h","src/uno_main_menu.cpp","src/uno_linux_camera_bridge.cpp"):
    f=root/name
    s=f.read_text(encoding='utf8')
    s=s.replace("!defined(UNO_LINUX_CAPTURE_BRIDGE)","(!defined(UNO_LINUX_CAPTURE_BRIDGE) && !defined(UNO_ANDROID_CAPTURE_BRIDGE))")
    s=s.replace("#if defined(UNO_LINUX_CAPTURE_BRIDGE)", "#if defined(UNO_LINUX_CAPTURE_BRIDGE) || defined(UNO_ANDROID_CAPTURE_BRIDGE)")
    f.write_text(s,encoding='utf8',newline='\n')

f="src/uno_linux_camera_bridge.cpp"
edit(root,f,"#include <SDL3/SDL.h>",'''#include <SDL3/SDL.h>
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
#include <jni.h>
#include "uno_android_camera_gate.h"
#endif''')
edit(root,f,"CameraState state;",'''CameraState state;
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
std::atomic<bool> camera_foreground{false};
uno::android_camera::PermissionGate runtime_permission;
void SDLCALL AndroidCameraPermission(void*,const char*,bool allowed) {
  runtime_permission.Complete(allowed);
}
#endif''')
edit(root,f,"  SDL_CameraID first=ids && count>0 ? ids[0] : 0;",'''  SDL_CameraID first=ids && count>0 ? ids[0] : 0;
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  for (int i=0; ids && i<count; ++i) {
    if (SDL_GetCameraPosition(ids[i])==SDL_CAMERA_POSITION_FRONT_FACING) {
      first=ids[i];
      break;
    }
  }
#endif''')
edit(root,f,"  if (state.denied) return kDenied;\n  const auto id=ProbeLocked();",'''  if (state.denied) return kDenied;
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  using uno::android_camera::Action;
  const auto action=uno::android_camera::Decide(GuideAllowsVideo(),state.allowed,
                              camera_foreground.load(),runtime_permission.Get());
  if (action==Action::kBlocked) return kDisconnected;
  if (action==Action::kDenied) return kDenied;
  if (action!=Action::kOpen) {
    if (action==Action::kRequest && runtime_permission.Begin() &&
        !SDL_RequestAndroidPermission("android.permission.CAMERA",AndroidCameraPermission,nullptr))
      runtime_permission.Complete(false);
    return kBusy;
  }
#endif
  const auto id=ProbeLocked();''')
edit(root,f,"void InitUnoUsbCamHost() {\n  std::lock_guard lock(state.mutex);",
'''static void InitHostLocked() {''')
edit(root,f,"void StopUnoUsbCamHost() {",'''void InitUnoUsbCamHost() {
  std::lock_guard lock(state.mutex);
  InitHostLocked();
}
void StopUnoUsbCamHost() {''')
edit(root,f,"  if (!allowed) CloseLocked();",'''  if (!allowed) CloseLocked();
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  else {
    runtime_permission.RetryDenied();
    InitHostLocked();
  }
#endif''')
edit(root,f,"extern \"C\" REX_FUNC(__imp__XUsbcamCreate)",'''#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
extern "C" JNIEXPORT void JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeSetCameraForeground(
    JNIEnv*,jclass,jboolean active) {
  camera_foreground.store(active==JNI_TRUE);
  if (active!=JNI_TRUE) {
    std::lock_guard lock(state.mutex);
    CloseLocked();
  }
}
#endif

extern "C" REX_FUNC(__imp__XUsbcamCreate)''')
# No camera device remains open during background transition.
edit(root,f,"  const bool packed=state.mode==4 && callback;",'''#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  if (!camera_foreground.load()) {ctx.r3.u64=kDisconnected;return;}
#endif
  const bool packed=state.mode==4 && callback;''')
edit(Path('private-deps/rexglue-src'),"thirdparty/CMakeLists.txt",'set(SDL_CAMERA OFF CACHE BOOL "" FORCE)',
'''if(ANDROID)
    set(SDL_CAMERA ON CACHE BOOL "" FORCE)
else()
    set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
endif()''')
edit(Path('private-app'),"src/com/blashted/unorecomp/android/UnoActivity.java",
'''    private String ownedId;''','''    private String ownedId;
    private static native void nativeSetCameraForeground(boolean active);

    @Override protected void onPause() {
        try { nativeSetCameraForeground(false); }
        catch (UnsatisfiedLinkError ignored) { /* SDL failed to load; no camera can be open. */ }
        super.onPause();
    }

    @Override protected void onResume() {
        super.onResume();
        try { nativeSetCameraForeground(true); }
        catch (UnsatisfiedLinkError ignored) { /* SDL failed to load; camera stays unavailable. */ }
    }''')

