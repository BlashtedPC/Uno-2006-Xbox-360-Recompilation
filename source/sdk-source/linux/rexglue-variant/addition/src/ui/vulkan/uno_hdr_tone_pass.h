// Private UNO work: post-Guide Vulkan HDR output. Not wired to WSI yet.
#pragma once
#include <rex/ui/vulkan/device.h>
#include <memory>
#include <span>
#include <vector>

namespace rex::ui::vulkan {
class UnoHdrTonePass {
 public:
  struct Input { VkImage image; VkImageView view; };

  // All inputs are encoded SDR, with UNORM (not sRGB-decoding) views.
  // Outputs are views of the exact acquired FP16/scRGB swapchain images.
  // The caller owns these inputs/views and their completion/retirement.
  static std::unique_ptr<UnoHdrTonePass> Create(const VulkanDevice& device,
                   VkExtent2D extent,std::span<const Input> inputs,
                   std::span<const VkImageView> sc_rgb_outputs);
  ~UnoHdrTonePass();
  UnoHdrTonePass(const UnoHdrTonePass&)=delete;
  UnoHdrTonePass& operator=(const UnoHdrTonePass&)=delete;

  // Invoke once per frame after closing guest+Guide render pass whose
  // composition attachment ended in COLOR_ATTACHMENT_OPTIMAL.
  // The caller has acquired output_index and waited input_index's last fence.
  // Caller must also drain outstanding draws before releasing this pass.
  bool Draw(VkCommandBuffer cmd,size_t input_index,size_t output_index,float nits) const;
 private:
  explicit UnoHdrTonePass(const VulkanDevice& device,VkExtent2D extent)
    : device_(device),extent_(extent) {}
  bool Initialize(std::span<const Input> inputs,std::span<const VkImageView> outputs);
  const VulkanDevice& device_;
  VkExtent2D extent_;
  std::vector<Input> inputs_;
  std::vector<VkDescriptorSet> sets_;
  std::vector<VkFramebuffer> targets_;
  VkDescriptorSetLayout set_layout_{VK_NULL_HANDLE};
  VkDescriptorPool pool_{VK_NULL_HANDLE};
  VkRenderPass pass_{VK_NULL_HANDLE};
  VkPipelineLayout layout_{VK_NULL_HANDLE};
  VkPipeline pipeline_{VK_NULL_HANDLE};
  VkSampler sampler_{VK_NULL_HANDLE};
};
}
