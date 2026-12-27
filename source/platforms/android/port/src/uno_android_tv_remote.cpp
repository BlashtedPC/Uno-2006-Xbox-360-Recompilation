#include <array>
#include <rex/input/input_system.h>
#include <rex/input/device_assignment.h>
#include <jni.h>
#include <SDL3/SDL.h>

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

namespace uno::android_ui {
namespace {
// The virtual remote shares UNO's first player with the first hardware pad.
// Other physical pads keep their ordered slots; the remote consumes none.
class TvRemoteAssignment final : public rex::input::DeviceAssignment {
 public:
  void OnDevicesChanged(const std::vector<rex::input::DeviceInfo>& devices) override {
    auto adjusted = devices;
    for (auto& device : adjusted)
      if (device.name == "UNO TV Remote") device.synthetic = true;
    uint32_t ordinal = 0;
    for (auto& device : adjusted)
      if (!device.synthetic) device.ordinal = ordinal++;
    slots_.OnDevicesChanged(adjusted);
  }

  void DevicesForUser(uint32_t user_index, std::vector<rex::input::DeviceId>& out) const override {
    slots_.DevicesForUser(user_index, out);
  }

 private:
  rex::input::SlotAssignment slots_;
};
}

void InstallTvRemoteAssignment(rex::system::IInputSystem* system) {
  if (!(SDL_GetNumberProperty(SDL_GetGlobalProperties(), "uno.android.external_input", 0) & 4))
    return;
  if (auto* input = dynamic_cast<rex::input::InputSystem*>(system))
    input->SetDeviceAssignment(std::make_unique<TvRemoteAssignment>());
}
}
