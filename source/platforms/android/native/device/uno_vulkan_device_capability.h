#pragma once
#include <cstdint>
namespace uno::setup {
constexpr bool SupportsDevice(uint32_t api,uint32_t kind) noexcept {
  const uint32_t variant=api>>29,major=(api>>22)&0x7f,minor=(api>>12)&0x3ff;
  return variant==0 && (major>1 || (major==1 && minor>=1)) && kind<=3;
}
}

