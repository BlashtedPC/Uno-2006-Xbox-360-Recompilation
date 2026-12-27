#pragma once
#include "uno_android_xr.h"
namespace uno::xr_android {
struct SourceImage {VkImage image{};uint32_t width{},height{};VkFormat format{VK_FORMAT_UNDEFINED};VkImageLayout layout{VK_IMAGE_LAYOUT_UNDEFINED};};
// Caller must own both images on the same graphics queue family. Guest final
// composition must include Guide/menus and have TRANSFER_SRC usage.
bool RecordPanelCopy(VkPhysicalDevice,VkCommandBuffer,const SourceImage&,PanelImage);
}
