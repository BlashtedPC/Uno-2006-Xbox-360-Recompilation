#pragma once
#include <atomic>

namespace uno::android_camera {
enum class Permission { kUnknown, kPending, kGranted, kDenied };
enum class Action { kBlocked, kRequest, kWait, kOpen, kDenied };

constexpr Action Decide(bool chat,bool saved,bool foreground,Permission permission) {
  if (!chat || !saved || !foreground) return Action::kBlocked;
  switch (permission) {
    case Permission::kUnknown: return Action::kRequest;
    case Permission::kPending: return Action::kWait;
    case Permission::kGranted: return Action::kOpen;
    case Permission::kDenied: return Action::kDenied;
  }
  return Action::kBlocked;
}

// An Android runtime permission callback changes only this state. It never
// starts capture; the caller must recheck both UNO settings and foreground.
class PermissionGate {
 public:
  Permission Get() const { return permission_.load(); }
  bool Begin() {
    auto expected=Permission::kUnknown;
    return permission_.compare_exchange_strong(expected,Permission::kPending);
  }
  void Complete(bool granted) {
    auto expected=Permission::kPending;
    permission_.compare_exchange_strong(expected,granted?Permission::kGranted:Permission::kDenied);
  }
  void RetryDenied() {
    auto expected=Permission::kDenied;
    permission_.compare_exchange_strong(expected,Permission::kUnknown);
  }
 private:
  std::atomic<Permission> permission_{Permission::kUnknown};
};
}

