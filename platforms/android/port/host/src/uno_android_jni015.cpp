#include "uno_fps_counter.h"
#include <array>


#include <jni.h>
#include "uno_android_boot_ready.h"
#include "uno_android_hud_insets.h"
#include <SDL3/SDL.h>
namespace uno {void SuspendCameraCapture015();}

namespace {
// All bridge calls come from the Android UI thread. SDL owns the event queue
// and samples the virtual device through its normal gamepad driver.
SDL_JoystickID tv_pad_id{};
SDL_Joystick* tv_pad{};
constexpr std::array kButtons{
    SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
    SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
    SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_START,
    SDL_GAMEPAD_BUTTON_GUIDE, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
};
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeTvRemote(
    JNIEnv*, jclass, jint mask) {
  if (mask < 0) {
    if (tv_pad) SDL_CloseJoystick(tv_pad);
    if (tv_pad_id) SDL_DetachVirtualJoystick(tv_pad_id);
    tv_pad = nullptr;
    tv_pad_id = 0;
    return JNI_TRUE;
  }
  if (!(SDL_WasInit(SDL_INIT_GAMEPAD) & SDL_INIT_GAMEPAD)) return JNI_FALSE;
  if (!tv_pad) {
    if (!mask) return JNI_TRUE;
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.nbuttons = static_cast<Uint16>(kButtons.size());
    desc.name = "UNO TV Remote";
    for (const auto button : kButtons) desc.button_mask |= 1u << button;
    tv_pad_id = SDL_AttachVirtualJoystick(&desc);
    if (!tv_pad_id) return JNI_FALSE;
    tv_pad = SDL_OpenJoystick(tv_pad_id);
    if (!tv_pad) {
      SDL_DetachVirtualJoystick(tv_pad_id);
      tv_pad_id = 0;
      return JNI_FALSE;
    }
  }
  // The virtual device numbers present buttons in ascending standard SDL order.
  for (unsigned i=0; i<kButtons.size(); ++i) {
    int index = 0;
    for (const auto other : kButtons) if (other < kButtons[i]) ++index;
    SDL_SetJoystickVirtualButton(tv_pad, index, bool(unsigned(mask) & (1u << i)));
  }
  return JNI_TRUE;
}


extern "C" JNIEXPORT void JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeSetExternalInput(JNIEnv*,jclass,jint mask) {
 SDL_SetNumberProperty(SDL_GetGlobalProperties(),"uno.android.external_input",mask&7);
}
extern "C" JNIEXPORT void JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeSetCameraForeground(JNIEnv*,jclass,jboolean active) {
 // The UI lifecycle only revokes capture. It never opens a camera or mic.
 SDL_SetBooleanProperty(SDL_GetGlobalProperties(),"uno.android.foreground",active==JNI_TRUE);
 if(active!=JNI_TRUE)uno::SuspendCameraCapture015();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeMainMenuReady(JNIEnv*,jclass) {
 return uno::android_boot::Ready()?JNI_TRUE:JNI_FALSE;
}
extern "C" JNIEXPORT void JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeResetMainMenuReady(JNIEnv*,jclass) {
 uno::android_boot::Reset();
}

extern "C" JNIEXPORT void JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeHudInsets(
    JNIEnv*,jclass,jint width,jint height,jint left,jint top,jint right,jint bottom) {
  uno::android_hud::insets.store(uno::android_hud::Pack(width,height,left,top,right,bottom),std::memory_order_release);
}

extern "C" JNIEXPORT jint JNICALL
Java_com_blashted_unorecomp_android_UnoActivity_nativeGameFrames(JNIEnv*,jclass) {
 return static_cast<jint>(uno::guest_frame_count.load(std::memory_order_relaxed));
}
