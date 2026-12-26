#pragma once
#include "uno_hdr_tone_pass.h"

namespace rex::ui::vulkan {
// Each slot belongs to one tracked paint submission. Final render pass must
// leave the UNORM image in COLOR_ATTACHMENT_OPTIMAL for the separate tone draw.
class UnoHdrComposition {
 public:
  static std::unique_ptr<UnoHdrComposition> Create(const VulkanDevice& device,
       VkExtent2D extent,VkFormat encoded_format,VkRenderPass composition_pass,size_t slot_count);
  ~UnoHdrComposition();
  UnoHdrComposition(const UnoHdrComposition&)=delete;
  UnoHdrComposition& operator=(const UnoHdrComposition&)=delete;
  VkFramebuffer framebuffer(size_t index) const {
    return index<slots_.size()?slots_[index].framebuffer:VK_NULL_HANDLE;
  }
  std::vector<UnoHdrTonePass::Input> Inputs() const;
 private:
  struct Slot {
    VkImage image{VK_NULL_HANDLE};
    VkDeviceMemory memory{VK_NULL_HANDLE};
    VkImageView view{VK_NULL_HANDLE};
    VkFramebuffer framebuffer{VK_NULL_HANDLE};
  };
  explicit UnoHdrComposition(const VulkanDevice& device) : device_(device) {}
  bool Initialize(VkExtent2D extent,VkFormat encoded_format,VkRenderPass composition_pass,size_t slot_count);
  const VulkanDevice& device_;
  std::vector<Slot> slots_;
};
}
