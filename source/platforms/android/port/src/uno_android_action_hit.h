#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>

namespace uno::android_ui {
struct ActionRow { float left, right, center_y; };
using ActionRows = std::array<std::optional<ActionRow>, 4>;

inline std::optional<std::size_t> ActionHit(const ActionRows& rows, float x, float y,
                                           bool generous_touch) {
  std::optional<std::size_t> target;
  float best = std::numeric_limits<float>::infinity();
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (!rows[i]) continue;
    const auto& row = *rows[i];
    if (!(x >= row.left && x < row.right)) continue;
    std::optional<float> upper, lower;
    for (std::size_t j = 0; j < rows.size(); ++j) {
      if (j == i || !rows[j]) continue;
      const auto& peer = *rows[j];
      const float delta = peer.center_y - row.center_y;
      if (std::abs(delta) < 1.0f || std::abs(delta) > (generous_touch ? 88.0f : 66.0f) ||
          row.left >= peer.right || peer.left >= row.right) continue;
      const float split = std::min(row.center_y, peer.center_y) + std::abs(delta) * 0.5f;
      if (delta < 0 && (!upper || split > *upper)) upper = split;
      if (delta > 0 && (!lower || split < *lower)) lower = split;
    }
    const bool stacked = generous_touch && (upper || lower);
    // Enlarge only away from the other options. The exact midpoint belongs to
    // the lower row; even moving prompts never claim the same vertical range.
    const float top = std::max(0.0f, upper.value_or(row.center_y - (stacked ? 62.0f : 33.0f)));
    const float bottom = std::min(720.0f, lower.value_or(row.center_y + (stacked ? 62.0f : 33.0f)));
    if (!(y >= top && y < bottom)) continue;
    const float distance = std::abs(y - row.center_y);
    if (distance < best) {
      best = distance;
      target = i;
    }
  }
  return target;
}
}
