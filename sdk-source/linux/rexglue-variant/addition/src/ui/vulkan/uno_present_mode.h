#pragma once
#include <vulkan/vulkan.h>
#include <algorithm>
#include <span>

namespace rex::ui::vulkan {
inline VkPresentModeKHR UnoSelectPresentMode(std::span<const VkPresentModeKHR> modes,
    bool may_tear, bool immediate, bool mailbox, bool relaxed) {
  const auto has=[modes](VkPresentModeKHR mode){return std::find(modes.begin(),modes.end(),mode)!=modes.end();};
  if (may_tear && immediate && has(VK_PRESENT_MODE_IMMEDIATE_KHR)) return VK_PRESENT_MODE_IMMEDIATE_KHR;
  if (mailbox && has(VK_PRESENT_MODE_MAILBOX_KHR)) return VK_PRESENT_MODE_MAILBOX_KHR;
  if (may_tear && relaxed && has(VK_PRESENT_MODE_FIFO_RELAXED_KHR)) return VK_PRESENT_MODE_FIFO_RELAXED_KHR;
  return VK_PRESENT_MODE_FIFO_KHR;
}
}
