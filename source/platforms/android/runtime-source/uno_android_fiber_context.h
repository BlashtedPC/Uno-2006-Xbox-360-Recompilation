#pragma once
#include <cstddef>
#include <cstdint>

namespace rex::thread {
struct alignas(16) UnoAndroidFiberContext {
  std::uint64_t x19_to_x30[12]{};
  std::uint64_t stack_top{};
  std::uint64_t reserved{};
  std::uint64_t d8_to_d15[8]{};
  std::uint64_t fpcr{};
  std::uint64_t fpsr{};
};
static_assert(offsetof(UnoAndroidFiberContext, x19_to_x30) == 0);
static_assert(offsetof(UnoAndroidFiberContext, stack_top) == 96);
static_assert(offsetof(UnoAndroidFiberContext, d8_to_d15) == 112);
static_assert(offsetof(UnoAndroidFiberContext, fpcr) == 176);
static_assert(offsetof(UnoAndroidFiberContext, fpsr) == 184);
static_assert(sizeof(UnoAndroidFiberContext) == 192);
extern "C" void uno_android_fiber_switch(UnoAndroidFiberContext*, const UnoAndroidFiberContext*) noexcept;
}

