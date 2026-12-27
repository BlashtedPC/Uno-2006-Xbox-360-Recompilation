#pragma once
#include <atomic>

namespace uno {
namespace avatar_preferences_detail {
// The UI thread publishes the effective CVar state after startup and reload.
// Before that first publication, fail closed for consumers on other threads.
inline std::atomic<bool> show_other_avatars{false};
}  // namespace avatar_preferences_detail

inline bool ShowOtherAvatarsEnabled() noexcept {
  return avatar_preferences_detail::show_other_avatars.load(std::memory_order_acquire);
}

inline void PublishAvatarVisibility(bool show) noexcept {
  avatar_preferences_detail::show_other_avatars.store(show, std::memory_order_release);
}
}  // namespace uno
