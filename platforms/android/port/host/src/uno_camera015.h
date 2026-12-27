#pragma once
// UNO TU5 webcam ABI restored from the retained 1.x bridge for the 0.15 runtime.
// No camera capture unless both the Guide and native Player Settings opt in.
#include <SDL3/SDL.h>
#include <rex/settings_registry.h>
#include <rex/memory/endian.h>
#include "uno_native_access015.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#if defined(__ANDROID__)
#define UNO_ANDROID_CAPTURE_BRIDGE 1
#include "uno_android_camera_gate.h"
#endif
namespace uno::camera015 {
namespace detail {
using namespace std::chrono;
constexpr uint32_t kInvalidHandle=6, kDenied=5, kInvalid=87, kShort=122;
constexpr uint32_t kBusy=170, kDisconnected=1167, kConversionFailed=1627;
struct CameraState {
  std::mutex mutex;
  SDL_Camera* device{};
  SDL_CameraID device_id{}, available_id{};
  bool initialized{}, allowed{}, denied{}, active{}, init_queued{};
  steady_clock::time_point next_init{};
  uint32_t handle{}, capacity{}, width{}, height{}, mode{}, view{1}, x{}, y{};
  steady_clock::time_point next_probe{}, next_open{};
  uint64_t last_frame{};
};
CameraState state;
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
bool IsForeground(){return SDL_GetBooleanProperty(SDL_GetGlobalProperties(),"uno.android.foreground",false);}
uno::android_camera::PermissionGate runtime_permission;
void SDLCALL AndroidCameraPermission(void*,const char*,bool allowed) {
  runtime_permission.Complete(allowed);
}
#endif
std::atomic<SDL_CameraID> capture_id{}, removed_id{};
std::atomic<int64_t> last_committed_frame_ms{};
bool SDLCALL ObserveCamera(void*, SDL_Event* event) {
  if (event->type==SDL_EVENT_CAMERA_DEVICE_REMOVED &&
      event->cdevice.which==capture_id.load(std::memory_order_acquire)) {
    removed_id.store(event->cdevice.which,std::memory_order_release);
  }
  return true;
}

// Call under the same mutex used by ReadFrame. Revoking the preference waits
// for any currently committing frame and releases the device before returning.
void CloseLocked() {
  capture_id.store(0,std::memory_order_release);
  if (state.device) SDL_CloseCamera(state.device);
  state.device=nullptr; state.device_id=0; state.last_frame=0;
  last_committed_frame_ms.store(0,std::memory_order_release);
}

void ResetGuestLocked() {
  CloseLocked();
  state.handle=state.capacity=state.width=state.height=state.mode=0;
  state.view=1; state.x=state.y=0; state.next_open={};
}

bool GuideAllowsVideo() {
  auto setting=REX_SETTINGS().Find("uno.video_chat"); return setting && setting.value()->GetText()=="true";
}

// Enumeration comes after Guide permission and never starts capture. V4L2
// enumerates availability and negotiated formats; it must not open a stream.
SDL_CameraID ProbeLocked(bool force=false) {
  if (!state.initialized || !GuideAllowsVideo()) return 0;
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  if (!IsForeground()) return 0;
#endif
  if (state.device && removed_id.exchange(0,std::memory_order_acq_rel)==state.device_id) {
    CloseLocked();force=true;
  }
  const auto now=steady_clock::now();
  if (!force && now<state.next_probe) return state.available_id;
  state.next_probe=now+milliseconds(250);
  int count=0;
  SDL_CameraID* ids=SDL_GetCameras(&count);
  SDL_CameraID first=ids && count>0 ? ids[0] : 0;
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  for (int i=0; ids && i<count; ++i) {
    if (SDL_GetCameraPosition(ids[i])==SDL_CAMERA_POSITION_FRONT_FACING) {
      first=ids[i];
      break;
    }
  }
#endif
  if (state.device) {
    const bool present=ids && std::find(ids,ids+std::max(0,count),state.device_id)!=ids+std::max(0,count);
    if (!present) CloseLocked();
    else first=state.device_id;
  }
  SDL_free(ids);
  state.available_id=first;
  return first;
}

uint32_t OpenLocked() {
  if (!state.allowed || !GuideAllowsVideo()) return kDisconnected;
  if (state.denied) return kDenied;
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  using uno::android_camera::Action;
  const auto action=uno::android_camera::Decide(GuideAllowsVideo(),state.allowed,
                              IsForeground(),runtime_permission.Get());
  if (action==Action::kBlocked) return kDisconnected;
  if (action==Action::kDenied) return kDenied;
  if (action!=Action::kOpen) {
    if (action==Action::kRequest && runtime_permission.Begin() &&
        !SDL_RequestAndroidPermission("android.permission.CAMERA",AndroidCameraPermission,nullptr))
      runtime_permission.Complete(false);
    return kBusy;
  }
#endif
  const auto id=ProbeLocked();
  if (!id) return kDisconnected;
  if (state.device) return 0;
  const auto now=steady_clock::now();
  if (now < state.next_open) return kBusy;
  state.next_open=now+seconds(1);
  const SDL_CameraSpec spec{SDL_PIXELFORMAT_RGBA32,SDL_COLORSPACE_SRGB,
                            int(state.width),int(state.height),30,1};
  state.device=SDL_OpenCamera(id,&spec);
  if (!state.device) return kDisconnected;
  state.device_id=id;
  capture_id.store(id,std::memory_order_release);
  return 0;
}

uint8_t* Writable(uint32_t address, uint64_t count) {
  if (!count || count>UINT32_MAX) return nullptr;
  uno::native015::Memory memory(REX_RUNTIME());
  return memory.Writable(address,size_t(count)) ? memory.TranslateVirtual(address) : nullptr;
}

struct Frame {
  SDL_Camera* device;
  SDL_Surface* frame;
  ~Frame() { if (frame) SDL_ReleaseCameraFrame(device,frame); }
};
struct Surface {
  SDL_Surface* surface;
  ~Surface() { if (surface) SDL_DestroySurface(surface); }
};
}

// SDL subsystem transitions are main-thread-only. Capture calls use the
// camera mutex and never initialize SDL from a guest or painter thread.
using namespace detail;
static void InitHostLocked() {
  if (state.initialized || !state.active || !GuideAllowsVideo()) return;
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  if(!IsForeground()) return;
#endif
  if (SDL_GetNumCameraDrivers()==0) return;
  state.initialized=SDL_InitSubSystem(SDL_INIT_CAMERA);
  if (state.initialized && !SDL_AddEventWatch(ObserveCamera,nullptr)) {
    SDL_QuitSubSystem(SDL_INIT_CAMERA);
    state.initialized=false;  // Do not keep a device without removal handling.
  }
}
inline void Start() {
  std::lock_guard lock(state.mutex);
  state.active=true;
  state.next_init={};
}
inline void InitUnoUsbCamHost() {
  {
    std::lock_guard lock(state.mutex);
    const auto now=steady_clock::now();
    if (!state.active || state.initialized || state.init_queued || now<state.next_init) return;
    state.init_queued=true;
    state.next_init=now+seconds(1);
  }
  if (!SDL_RunOnMainThread([](void*) {
        std::lock_guard lock(state.mutex);
        state.init_queued=false;
        InitHostLocked();
      },nullptr,false)) {
    std::lock_guard lock(state.mutex);
    state.init_queued=false;
  }
}
inline void StopUnoUsbCamHost() {
  bool quit=false;
  {
    std::lock_guard lock(state.mutex);
    state.active=false;
    ResetGuestLocked();
    state.allowed=state.denied=false;
    state.available_id=0; state.next_probe={};
    quit=state.initialized;
    if (quit) SDL_RemoveEventWatch(ObserveCamera,nullptr);
    removed_id.store(0,std::memory_order_release);
    state.initialized=false;
  }
  // The game never owns a device past Stop. SDL_Quit releases any residual
  // subsystem reference if the event loop is already gone.
  if (quit) (void)SDL_RunOnMainThread([](void*){SDL_QuitSubSystem(SDL_INIT_CAMERA);},nullptr,false);
}
inline void SetUsbCamHostCaptureAllowed(bool allowed) {
  std::lock_guard lock(state.mutex);
  if (state.allowed==allowed) return;
  state.allowed=allowed;
  state.denied=false;
  if (!allowed) CloseLocked();
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  else {
    runtime_permission.RetryDenied();
  }
#endif
  state.next_open={};
}
inline bool HasRecentCommittedFrame() {
  const auto last=last_committed_frame_ms.load(std::memory_order_acquire);
  const auto now=duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
  return last>0 && now>=last && now-last<2000;
}
inline bool IsUsbCamHostDeviceAvailable() {
  // Default-off video should not contend on the camera state mutex during
  // guest input polls or menu refreshes. ProbeLocked rechecks permission
  // under the lock, so enabling/disabling capture remains authoritative.
  if (!GuideAllowsVideo()) return false;
  std::lock_guard lock(state.mutex);
  return !state.denied && ProbeLocked()!=0;
}
inline void Suspend() {std::lock_guard lock(state.mutex);CloseLocked();}
inline void TickUI() {
  if (!GuideAllowsVideo()) {SetUsbCamHostCaptureAllowed(false);return;}
  InitUnoUsbCamHost();
}

extern "C" REX_FUNC(__imp__XUsbcamCreate) {
  const uint32_t handle=ctx.r3.u32,capacity=ctx.r4.u32;
  uint8_t* result=Writable(ctx.r5.u32,sizeof(uint32_t));
  if (!handle || !capacity || !result) {ctx.r3.u64=kInvalid;return;}
  std::lock_guard lock(state.mutex);
  ResetGuestLocked();
  state.handle=handle;state.capacity=capacity;
  rex::memory::store_and_swap<uint32_t>(result,handle);
  ctx.r3.u64=0;
}
extern "C" REX_FUNC(__imp__XUsbcamDestroy) {
  std::lock_guard lock(state.mutex);
  if (!state.handle || ctx.r3.u32!=state.handle) {ctx.r3.u64=kInvalidHandle;return;}
  ResetGuestLocked();
  ctx.r3.u64=0;
}
extern "C" REX_FUNC(__imp__XUsbcamSetCaptureMode) {
  std::lock_guard lock(state.mutex);
  if (!state.handle || ctx.r3.u32!=state.handle) {ctx.r3.u64=kInvalidHandle;return;}
  const uint32_t w=ctx.r6.u32,h=ctx.r7.u32,mode=ctx.r4.u32;
  if (!w || !h || w>4096 || h>4096 || uint64_t(w)*h*4>state.capacity) {ctx.r3.u64=kInvalid;return;}
  if (w!=state.width || h!=state.height || mode!=state.mode) {
    CloseLocked();state.next_open={};
  }
  state.width=w;state.height=h;state.mode=mode;
  ctx.r3.u64=state.allowed ? OpenLocked() : 0;
}
extern "C" REX_FUNC(__imp__XUsbcamSetConfig) { /* Shipped Windows handler leaves r3 unchanged. */ }
extern "C" REX_FUNC(__imp__XUsbcamSetView) {
  std::lock_guard lock(state.mutex);
  if (!state.handle || ctx.r3.u32!=state.handle) {ctx.r3.u64=kInvalidHandle;return;}
  const uint32_t view=ctx.r4.u32;
  if (view!=1 && view!=2 && view!=4) {ctx.r3.u64=kInvalid;return;}
  const bool deferred=!state.allowed && state.initialized;
  if (!state.device && !deferred) {ctx.r3.u64=kDisconnected;return;}
  state.view=view;state.x=ctx.r5.u32;state.y=ctx.r6.u32;
  ctx.r3.u64=0;
}
extern "C" REX_FUNC(__imp__XUsbcamReadFrame) {
  const uint32_t guest=ctx.r4.u32, extent=ctx.r5.u32;
  const bool callback=ctx.r6.u32 && ctx.r7.u32;
  std::lock_guard lock(state.mutex);
  if (!state.handle || ctx.r3.u32!=state.handle) {ctx.r3.u64=kInvalidHandle;return;}
  if (!state.allowed || !GuideAllowsVideo() || !state.width || !state.height) {
    ctx.r3.u64=kDisconnected;return;
  }
#if defined(UNO_ANDROID_CAPTURE_BRIDGE)
  if (!IsForeground()) {ctx.r3.u64=kDisconnected;return;}
#endif
  const bool packed=state.mode==4 && callback;
  const uint32_t row=state.width*(packed?2u:4u),pitch=packed?extent:row;
  const uint64_t span=uint64_t(state.height-1)*pitch+row;
  if ((packed && (state.width&1u)) || pitch<row || pitch>state.capacity ||
      span>state.capacity || (!packed && span>extent)) {ctx.r3.u64=kShort;return;}
  if (!Writable(guest,span)) {ctx.r3.u64=kInvalid;return;}
  if (const auto status=OpenLocked()) {ctx.r3.u64=status;return;}
  const auto permission=SDL_GetCameraPermissionState(state.device);
  if (permission<0) {CloseLocked();state.denied=true;ctx.r3.u64=kDenied;return;}
  if (permission==0) {ctx.r3.u64=kBusy;return;}
  uint64_t timestamp=0;
  Frame frame{state.device,SDL_AcquireCameraFrame(state.device,&timestamp)};
  if (!frame.frame || !timestamp || timestamp<=state.last_frame) {ctx.r3.u64=kBusy;return;}
  const auto* rgba=frame.frame;
  Surface view{nullptr}, output{nullptr};
  if (!rgba->pixels || rgba->format!=SDL_PIXELFORMAT_RGBA32 ||
      rgba->w!=int(state.width) || rgba->h!=int(state.height) ||
      rgba->pitch<int(state.width*4)) {ctx.r3.u64=kConversionFailed;return;}
  // Views are calculated in software so hosts without V4L2 zoom controls
  // still have a stable preview. Hardware scale/sign parity needs Deck QA.
  if (state.view>1) {
    const int w=int(state.width),h=int(state.height);
    const int cw=std::max(1,w/int(state.view)),ch=std::max(1,h/int(state.view));
    const int sx=std::clamp<int64_t>(int64_t(w-cw)/2+int32_t(state.x),0,w-cw);
    const int sy=std::clamp<int64_t>(int64_t(h-ch)/2+int32_t(state.y),0,h-ch);
    const SDL_Rect rect{sx,sy,cw,ch};
    view.surface=SDL_CreateSurface(w,h,SDL_PIXELFORMAT_RGBA32);
    if (!view.surface || !SDL_BlitSurfaceScaled(frame.frame,&rect,view.surface,nullptr,SDL_SCALEMODE_LINEAR)) {
      ctx.r3.u64=kConversionFailed;return;
    }
    rgba=view.surface;
  }
  if (packed) {
    output.surface=SDL_CreateSurface(rgba->w,rgba->h,SDL_PIXELFORMAT_YUY2);
    if (!output.surface || !SDL_ConvertPixels(rgba->w,rgba->h,rgba->format,rgba->pixels,rgba->pitch,
                       SDL_PIXELFORMAT_YUY2,output.surface->pixels,output.surface->pitch)) {
      ctx.r3.u64=kConversionFailed;return;
    }
    rgba=output.surface;
  }
  // Protect the guest again after the host conversion; no writes or completion
  // occurred on failures. Only visible bytes are committed, never pitch padding.
  if (removed_id.load(std::memory_order_acquire)==state.device_id) {
    ctx.r3.u64=kDisconnected;return;
  }
  uint8_t* destination=Writable(guest,span);
  if (!destination) {ctx.r3.u64=kInvalid;return;}
  for (uint32_t y=0;y<state.height;++y)
    std::memcpy(destination+size_t(y)*pitch,static_cast<const uint8_t*>(rgba->pixels)+size_t(y)*rgba->pitch,row);
  state.last_frame=timestamp;
  last_committed_frame_ms.store(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count(),std::memory_order_release);
  ctx.r3.u64=0;
}

} // namespace uno::camera015
