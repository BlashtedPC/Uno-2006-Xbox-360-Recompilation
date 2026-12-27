#pragma once
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_VULKAN
#define XR_NO_PROTOTYPES
#include <jni.h>
#include <vulkan/vulkan.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace uno::xr_android {
enum class InputMode { kController,kHands,kGaze };
struct Request {
    InputMode input{InputMode::kController};
    bool hands_consent{};
    bool gaze_consent{};
};
struct Capabilities {
    bool available{};
    bool hands{};
    bool gaze{};
    InputMode mode{InputMode::kController};
};
struct PanelImage {
    VkImage swapchain_image{};
    uint32_t width{},height{};
    VkFormat format{VK_FORMAT_UNDEFINED};
};
struct PointerEvent {
    bool tracking{}, pressed{}, released{};
    float u{},v{};
};
class Runtime {
 public:
    Runtime();
    ~Runtime();
    Runtime(const Runtime&)=delete; Runtime& operator=(const Runtime&)=delete;
    // Activity must live until Close(), which the owning XR thread calls.
    XrResult Open(JavaVM* vm,jobject activity,Request request);
    void Close();
    const Capabilities& Caps() const;
    std::string_view Reason() const;
    // Device/instance must be created through these factories on immersive
    // startup (before ordinary UNO Vulkan device creation). Caller owns VK.
    XrResult CreateInstance(const VkInstanceCreateInfo&,VkInstance&,VkResult&);
    XrResult RequiredPhysicalDevice(VkInstance,VkPhysicalDevice&);
    XrResult CreateDevice(VkPhysicalDevice,const VkDeviceCreateInfo&,VkDevice&,VkResult&);
    XrResult StartPanel(VkInstance,VkPhysicalDevice,VkDevice,uint32_t queue_family,
                        uint32_t queue_index,uint32_t width,uint32_t height);
    // Only call on the XR thread while app foreground. Producing UNO image,
    // blit and synchronization belong to the Vulkan presenter callback.
    using CopyFrame=std::function<bool(PanelImage)>;
    using Dispatch=std::function<void(PointerEvent)>;
    XrResult Frame(const CopyFrame&,const Dispatch&);
    void CancelInput(const Dispatch&);
    bool Active() const;
 private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};
}
