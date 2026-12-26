#include "uno_hdr_composition.h"
#include <rex/ui/vulkan/instance.h>

namespace rex::ui::vulkan {
std::unique_ptr<UnoHdrComposition> UnoHdrComposition::Create(const VulkanDevice& device,
    VkExtent2D extent,VkFormat format,VkRenderPass pass,size_t count) {
  auto bundle=std::unique_ptr<UnoHdrComposition>(new UnoHdrComposition(device));
  if (!bundle->Initialize(extent,format,pass,count)) return {};
  return bundle;
}
UnoHdrComposition::~UnoHdrComposition() {
  const auto& f=device_.functions();const auto d=device_.device();
  // Caller has retired submissions and destroyed tone-pass descriptors.
  for (auto& slot:slots_) {
    if(slot.framebuffer) f.vkDestroyFramebuffer(d,slot.framebuffer,nullptr);
    if(slot.view) f.vkDestroyImageView(d,slot.view,nullptr);
    if(slot.image) f.vkDestroyImage(d,slot.image,nullptr);
    if(slot.memory) f.vkFreeMemory(d,slot.memory,nullptr);
  }
}
std::vector<UnoHdrTonePass::Input> UnoHdrComposition::Inputs() const {
  std::vector<UnoHdrTonePass::Input> inputs;
  inputs.reserve(slots_.size());
  for(const auto& slot:slots_) inputs.push_back({slot.image,slot.view});
  return inputs;
}
bool UnoHdrComposition::Initialize(VkExtent2D extent,VkFormat encoded_format,
                                   VkRenderPass composition_pass,size_t slot_count) {
  if (!extent.width || !extent.height || !composition_pass || !slot_count || slot_count>8 ||
      (encoded_format!=VK_FORMAT_R8G8B8A8_UNORM && encoded_format!=VK_FORMAT_B8G8R8A8_UNORM)) return false;
  const auto physical=device_.physical_device();const auto& inf=device_.vulkan_instance()->functions();
  const auto& f=device_.functions();const auto d=device_.device();
  VkFormatProperties properties{};
  inf.vkGetPhysicalDeviceFormatProperties(physical,encoded_format,&properties);
  constexpr auto needed=VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT |
                        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
  if((properties.optimalTilingFeatures&needed)!=needed) return false;
  VkPhysicalDeviceMemoryProperties memories{};
  inf.vkGetPhysicalDeviceMemoryProperties(physical,&memories);
  slots_.resize(slot_count);
  for(auto& slot:slots_) {
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType=VK_IMAGE_TYPE_2D;ci.format=encoded_format;ci.extent={extent.width,extent.height,1};
    ci.mipLevels=1;ci.arrayLayers=1;ci.samples=VK_SAMPLE_COUNT_1_BIT;
    ci.tiling=VK_IMAGE_TILING_OPTIMAL;ci.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
    ci.sharingMode=VK_SHARING_MODE_EXCLUSIVE;ci.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    if (f.vkCreateImage(d,&ci,nullptr,&slot.image)!=VK_SUCCESS) return false;
    VkMemoryRequirements r{};f.vkGetImageMemoryRequirements(d,slot.image,&r);
    uint32_t type=0;
    while(type<memories.memoryTypeCount && (!(r.memoryTypeBits&(uint32_t(1)<<type)) ||
           !(memories.memoryTypes[type].propertyFlags&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))) ++type;
    if(type==memories.memoryTypeCount) return false;
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize=r.size;ai.memoryTypeIndex=type;
    if(f.vkAllocateMemory(d,&ai,nullptr,&slot.memory)!=VK_SUCCESS ||
       f.vkBindImageMemory(d,slot.image,slot.memory,0)!=VK_SUCCESS) return false;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image=slot.image;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=encoded_format;
    vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    if(f.vkCreateImageView(d,&vi,nullptr,&slot.view)!=VK_SUCCESS) return false;
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass=composition_pass;fi.attachmentCount=1;fi.pAttachments=&slot.view;
    fi.width=extent.width;fi.height=extent.height;fi.layers=1;
    if(f.vkCreateFramebuffer(d,&fi,nullptr,&slot.framebuffer)!=VK_SUCCESS) return false;
  }
  return true;
}
}
