#include "uno_android_xr_vulkan.h"
namespace uno::xr_android {
bool RecordPanelCopy(VkPhysicalDevice physical,VkCommandBuffer cmd,const SourceImage& source,PanelImage dest) {
    if(!physical||!cmd||!source.image||!dest.swapchain_image||source.image==dest.swapchain_image||
       !source.width||!source.height||!dest.width||!dest.height||source.width>8192||source.height>8192||
       dest.width>4096||dest.height>4096||source.layout==VK_IMAGE_LAYOUT_PREINITIALIZED||
       source.layout==VK_IMAGE_LAYOUT_UNDEFINED||source.format==VK_FORMAT_UNDEFINED||
       dest.format==VK_FORMAT_UNDEFINED)return false;
    VkFormatProperties src{},dst{};
    vkGetPhysicalDeviceFormatProperties(physical,source.format,&src);
    vkGetPhysicalDeviceFormatProperties(physical,dest.format,&dst);
    if(!(src.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT)||
       !(dst.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT))return false;
    const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    const auto barrier=[&](VkImage image,VkImageLayout from,VkImageLayout to,
                          VkAccessFlags src_access,VkAccessFlags dst_access){
        VkImageMemoryBarrier b{};
        b.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;b.image=image;b.oldLayout=from;b.newLayout=to;
        b.srcAccessMask=src_access;b.dstAccessMask=dst_access;b.subresourceRange=all;
        b.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        return b;
    };
    constexpr auto memory=VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_MEMORY_READ_BIT;
    const VkImageMemoryBarrier before[]{
       barrier(source.image,source.layout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,memory,VK_ACCESS_TRANSFER_READ_BIT),
       barrier(dest.swapchain_image,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               memory,VK_ACCESS_TRANSFER_WRITE_BIT)
    };
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0,0,nullptr,0,nullptr,2,before);
    VkImageBlit area{};
    area.srcSubresource=area.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
    area.srcOffsets[1]={int32_t(source.width),int32_t(source.height),1};
    area.dstOffsets[1]={int32_t(dest.width),int32_t(dest.height),1};
    const VkFilter filter=(src.optimalTilingFeatures&VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)?
                          VK_FILTER_LINEAR:VK_FILTER_NEAREST;
    vkCmdBlitImage(cmd,source.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   dest.swapchain_image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&area,filter);
    const VkImageMemoryBarrier after[]{
       barrier(source.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,source.layout,VK_ACCESS_TRANSFER_READ_BIT,memory),
       barrier(dest.swapchain_image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_ACCESS_TRANSFER_WRITE_BIT,VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT)
    };
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         0,0,nullptr,0,nullptr,2,after);
    return true;
}
}
