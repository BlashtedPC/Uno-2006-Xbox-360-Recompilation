#pragma once
#include <vulkan/vulkan.h>
#include <array>
#include <span>
#include <algorithm>
#include <cmath>

namespace uno::hdr {
enum class DisabledReason { kNotRequested, kNoExtension, kNoCompositionPath, kNoSurfacePair,
                            kNoAttachmentSupport, kNone };
struct Decision {
  VkSurfaceFormatKHR pair;
  DisabledReason why;
  bool active() const { return why == DisabledReason::kNone; }
};
// Absent or ambiguous capabilities never promote SDR into an HDR swapchain.
inline constexpr Decision Select(bool requested, bool ext_enabled, bool compositing_ready,
                                VkFormatFeatureFlags features,
                                std::span<const VkSurfaceFormatKHR> candidates,
                                VkSurfaceFormatKHR sdr) {
  constexpr VkSurfaceFormatKHR fp16{VK_FORMAT_R16G16B16A16_SFLOAT,
                                     VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT};
  if (!requested) return {sdr,DisabledReason::kNotRequested};
  if (!ext_enabled) return {sdr,DisabledReason::kNoExtension};
  if (!compositing_ready) return {sdr,DisabledReason::kNoCompositionPath};
  if (std::none_of(candidates.begin(),candidates.end(),[fp16](const auto& s) {
      return s.format==fp16.format && s.colorSpace==fp16.colorSpace;
  })) return {sdr,DisabledReason::kNoSurfacePair};
  if (!(features & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT))
    return {sdr,DisabledReason::kNoAttachmentSupport};
  return {fp16,DisabledReason::kNone};
}

inline float PaperWhiteScale(float nits) {
  return std::clamp(std::isfinite(nits)?nits:200.0f,80.0f,2000.0f)/80.0f;
}
inline float Decode(float sample) {
  return sample<=0.04045f ? sample/12.92f : std::pow((sample+0.055f)/1.055f, 2.4f);
}
inline std::array<float,4> LinearOutput(const std::array<float,4>& sdr,float nits) {
  const auto scale=PaperWhiteScale(nits);
  return {Decode(sdr[0])*scale,Decode(sdr[1])*scale,Decode(sdr[2])*scale,1.0f};
}
}
