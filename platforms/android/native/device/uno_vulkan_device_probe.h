#pragma once
#include <vulkan/vulkan.h>
#include <array>
#include "uno_vulkan_device_capability.h"
namespace uno::setup {
struct ProbeInstance {
  VkInstance value=VK_NULL_HANDLE;
  PFN_vkDestroyInstance destroy=nullptr;
  ~ProbeInstance(){if(value&&destroy)destroy(value,nullptr);}
};
template<class T> T Global(PFN_vkGetInstanceProcAddr get,const char* name){
  return reinterpret_cast<T>(get(VK_NULL_HANDLE,name));
}
template<class T> T Local(PFN_vkGetInstanceProcAddr get,VkInstance instance,const char* name){
  return reinterpret_cast<T>(get(instance,name));
}
// 1 verified GPU; 0 not supported; -1 unable to query.
inline int ProbePhysicalDevice(PFN_vkGetInstanceProcAddr get){
  if(!get)return -1;
  auto ver=Global<PFN_vkEnumerateInstanceVersion>(get,"vkEnumerateInstanceVersion");
  uint32_t loader=VK_API_VERSION_1_0;
  if(!ver)return 0;
  if(ver(&loader)!=VK_SUCCESS)return -1;
  if(!SupportsDevice(loader,0))return 0;
  auto create=Global<PFN_vkCreateInstance>(get,"vkCreateInstance");
  if(!create)return -1;
  VkApplicationInfo app{};app.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app.pApplicationName="UNO Setup capability check";app.apiVersion=VK_API_VERSION_1_1;
  VkInstanceCreateInfo info{};info.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;info.pApplicationInfo=&app;
  ProbeInstance instance;if(create(&info,nullptr,&instance.value)!=VK_SUCCESS)return -1;
  instance.destroy=Local<PFN_vkDestroyInstance>(get,instance.value,"vkDestroyInstance");
  auto enumerate=Local<PFN_vkEnumeratePhysicalDevices>(get,instance.value,"vkEnumeratePhysicalDevices");
  auto properties=Local<PFN_vkGetPhysicalDeviceProperties>(get,instance.value,"vkGetPhysicalDeviceProperties");
  if(!instance.destroy||!enumerate||!properties)return -1;
  std::array<VkPhysicalDevice,64> devices{};uint32_t count=uint32_t(devices.size());
  if(enumerate(instance.value,&count,devices.data())!=VK_SUCCESS||count>devices.size())return -1;
  for(uint32_t i=0;i<count;++i){
    if(!devices[i])continue;
    VkPhysicalDeviceProperties props{};properties(devices[i],&props);
    if(SupportsDevice(props.apiVersion,props.deviceType))return 1;
  }
  return 0;
}
}
