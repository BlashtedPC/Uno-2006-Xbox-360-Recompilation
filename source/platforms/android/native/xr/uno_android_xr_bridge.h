#pragma once
#include "uno_android_xr_cursor.h"
#include "uno_android_xr_vulkan.h"
#include <optional>
#if defined(__ANDROID__)
#define UNO_XR_API __attribute__((visibility("default")))
#else
#define UNO_XR_API
#endif
namespace uno::xr_android::bridge {
UNO_XR_API bool Arm(JNIEnv*,jobject,Request);
UNO_XR_API bool Enabled();
UNO_XR_API void Foreground(bool);
UNO_XR_API void Stop();
UNO_XR_API std::optional<VkResult> CreateInstance(const VkInstanceCreateInfo&,VkInstance*);
UNO_XR_API VkPhysicalDevice RequiredPhysical(VkInstance);
UNO_XR_API std::optional<VkResult> CreateDevice(VkPhysicalDevice,const VkDeviceCreateInfo&,VkDevice*);
UNO_XR_API void DropForDestroyedDevice(VkDevice);
UNO_XR_API void Paint(VkInstance,VkPhysicalDevice,VkDevice,uint32_t family,VkQueue,const SourceImage&);
UNO_XR_API std::optional<Cursor> Pointer();
}
