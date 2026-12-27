#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <random>
#include <vector>

namespace uno {
class DailyFactRotation {
 public:
  void Reset(std::uint32_t day, std::size_t count) {
    order_.resize(count);
    std::iota(order_.begin(), order_.end(), std::size_t{0});
    // A new order every launch; it then holds until the game is closed.
    static const std::uint32_t boot = std::random_device{}();
    std::seed_seq seed{day, boot, 0x554E4F75u};
    std::mt19937 random(seed);
    std::shuffle(order_.begin(), order_.end(), random);
    next_ = 0;
  }

  // The ticker calls this only after validating the nonempty shipped fact list.
  std::size_t Next() {
    const auto value = order_[next_];
    if (++next_ == order_.size()) next_ = 0;
    return value;
  }

 private:
  std::vector<std::size_t> order_;
  std::size_t next_ = 0;
};
}  // namespace uno
