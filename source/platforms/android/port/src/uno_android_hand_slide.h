#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace uno::android_ui {
struct SlideSample {
  int count = 0;
  uint64_t device = 0, finger = 0;
  float x = 0, y = 0;
};
struct SlideRect {
  float left, top, right, bottom;
  bool Contains(float x, float y) const {
    return x >= left && x < right && y >= top && y < bottom;
  }
};
inline constexpr float kSlideStripWidth = 54.0f;
inline constexpr float kSlideStripHeight = 32.0f;
inline constexpr float kSlideStepPixels = 22.0f;
inline constexpr uint64_t kSlideStepIntervalMs = 90;

inline constexpr SlideRect HandSlideHitbox(float portrait_x, float portrait_y) {
  // Center on the 75px portrait and start just below its nameplate.
  const float x = std::clamp(portrait_x + (75.0f - kSlideStripWidth) * 0.5f,
                             8.0f, 960.0f - 8.0f - kSlideStripWidth);
  const float y = std::clamp(portrait_y + 108.0f, 8.0f, 540.0f - 8.0f - kSlideStripHeight);
  return {x, y, x + kSlideStripWidth, y + kSlideStripHeight};
}
inline constexpr SlideRect HandSlidePlayHitbox(float portrait_x, float portrait_y) {
  constexpr float width = 103.0f, height = 38.0f;
  constexpr float margin = 8.0f;
  // The badge/level column is centered 92px from the portrait's left.
  // Reserve room for its widest chip as well as a gap to the touch target.
  const float award_right = std::max(margin, portrait_x + 120.0f);
  const float right = std::min(960.0f - margin, award_right + width);
  if (right - award_right >= 78.0f) {
    const float y = std::clamp(portrait_y + 21.0f, margin, 540.0f - margin - height);
    return {award_right, y, right, y + height};
  }
  // Unusual seat positions with no side clearance use the clear lane above
  // the portrait; don't clamp leftward into the badge and rank column.
  const float x = std::clamp(portrait_x + 75.0f, margin, 960.0f - margin - width);
  const float y = std::clamp(portrait_y >= 54.0f ? portrait_y - 46.0f : portrait_y + 107.0f,
                             margin, 540.0f - margin - height);
  return {x, y, x + width, y + height};
}
// Relative drag, not a scrollbar: each deliberate displacement selects one
// card, with a time gate and no fling, auto-repeat, or wraparound.
class HandSlide {
 public:
  int Feed(SlideSample sample, SlideRect rect, uint64_t ms, bool enabled) {
    if (sample.count == 0) {
      blocked_ = false;
      active_ = false;
      return 0;
    }
    if (!enabled || sample.count != 1 || !std::isfinite(sample.x) || !std::isfinite(sample.y)) {
      active_ = false;
      blocked_ = true;
    }
    if (blocked_) return 0;
    if (!active_) {
      if (!rect.Contains(sample.x, sample.y)) {
        blocked_ = true;
        return 0;
      }
      active_ = true;
      anchor_ = sample.x;
      origin_y_ = sample.y;
      device_ = sample.device;
      finger_ = sample.finger;
      next_ms_ = ms;
      return 0;
    }
    if (device_ != sample.device || finger_ != sample.finger || std::abs(sample.y - origin_y_) > 38.0f) {
      active_ = false;
      blocked_ = true;
      return 0;
    }
    const float delta = sample.x - anchor_;
    if (std::abs(delta) < kSlideStepPixels || ms < next_ms_) return 0;
    anchor_ = sample.x;
    next_ms_ = ms + kSlideStepIntervalMs;
    return delta > 0 ? 1 : -1;
  }
  bool Active() const { return active_; }

 private:
  uint64_t device_ = 0, finger_ = 0, next_ms_ = 0;
  float anchor_ = 0, origin_y_ = 0;
  bool active_ = false, blocked_ = false;
};

inline unsigned NextCard(unsigned selected, unsigned n, int dir) {
  if (!n || selected >= n) return 0;
  if (dir < 0) return selected ? selected - 1 : 0;
  return dir > 0 && selected < n - 1 ? selected + 1 : selected;
}
}  // namespace uno::android_ui

