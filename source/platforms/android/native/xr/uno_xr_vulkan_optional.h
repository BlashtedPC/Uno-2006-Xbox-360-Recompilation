#pragma once
#include "uno_xr_optional.h"
#include <vulkan/vulkan.h>
#include <optional>
namespace uno::xr_optional {
inline std::optional<VkResult> Instance(const VkInstanceCreateInfo& ci,VkInstance* out){
  if(!Enabled())return {};
  static auto fn=Find<int(*)(const VkInstanceCreateInfo*,VkInstance*,VkResult*)>("UnoXR_Instance");
  VkResult result{};if(fn&&fn(&ci,out,&result))return result;return {};
}
inline VkPhysicalDevice Physical(VkInstance instance){
  if(!Enabled())return VK_NULL_HANDLE;
  static auto fn=Find<VkPhysicalDevice(*)(VkInstance)>("UnoXR_Physical");return fn?fn(instance):VK_NULL_HANDLE;
}
inline std::optional<VkResult> Device(VkPhysicalDevice phys,const VkDeviceCreateInfo& ci,VkDevice* out){
  if(!Enabled())return {};
  static auto fn=Find<int(*)(VkPhysicalDevice,const VkDeviceCreateInfo*,VkDevice*,VkResult*)>("UnoXR_Device");
  VkResult result{};if(fn&&fn(phys,&ci,out,&result))return result;return {};
}
inline void DropDevice(VkDevice device){
  if(!Armed())return;
  static auto fn=Find<void(*)(VkDevice)>("UnoXR_DropDevice");if(fn)fn(device);
}
inline void Paint(VkInstance inst,VkPhysicalDevice phys,VkDevice dev,uint32_t family,VkQueue queue,VkImage image,uint32_t w,uint32_t h,VkFormat format,VkImageLayout layout){
  if(!Enabled())return;
  static auto fn=Find<void(*)(VkInstance,VkPhysicalDevice,VkDevice,uint32_t,VkQueue,VkImage,uint32_t,uint32_t,VkFormat,VkImageLayout)>("UnoXR_Paint");
  if(fn)fn(inst,phys,dev,family,queue,image,w,h,format,layout);
}
}
