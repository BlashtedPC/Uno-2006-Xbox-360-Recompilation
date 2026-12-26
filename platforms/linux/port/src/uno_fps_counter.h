#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>

namespace uno {
inline std::atomic<uint32_t> guest_frame_count{0};
class FrameRateSample {
 public:
  using Clock = std::chrono::steady_clock;
  std::optional<unsigned> Update(Clock::time_point now, uint32_t frames) {
    if (!last_) {
      last_ = now;
      previous_ = frames;
    } else if (const auto seconds = std::chrono::duration<double>(now - *last_).count();
               seconds >= 1.0) {
      // Unsigned subtraction preserves deltas if the counter wraps.
      const auto delta = uint32_t(frames - previous_);
      // Do not average a suspended app across the resume gap.
      rate_ = seconds > 3.0 ? std::optional<unsigned>{}
                            : std::optional<unsigned>(unsigned(delta / seconds + 0.5));
      last_ = now;
      previous_ = frames;
    }
    return rate_;
  }
 private:
  std::optional<Clock::time_point> last_;
  std::optional<unsigned> rate_;
  uint32_t previous_ = 0;
};
}
