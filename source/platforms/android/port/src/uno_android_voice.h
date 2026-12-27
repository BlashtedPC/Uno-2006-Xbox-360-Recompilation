#pragma once
#include <atomic>
#include <cstdint>
#include "uno_android_camera_gate.h"

namespace uno::android_voice {
class Hold {
 public:
  bool Update(bool enabled, unsigned count, std::uint64_t device, std::uint64_t finger, bool inside) {
    if (!count) { seen_=false; armed_=false; return false; }
    if (!enabled || count!=1) { seen_=true; armed_=false; return false; }
    if (!seen_) { seen_=true; armed_=inside; device_=device; finger_=finger; }
    if (!inside || device!=device_ || finger!=finger_) armed_=false;
    return armed_;
  }
 private:
  bool seen_=false, armed_=false;
  std::uint64_t device_=0,finger_=0;
};
#if defined(UNO_ANDROID_PORT)
inline std::atomic<bool> foreground{false};
inline std::atomic<bool> touch_held{false};
inline std::atomic<std::uint64_t> touch_updated{0};
bool CanTransmit(bool wants_audio);
#endif
}

