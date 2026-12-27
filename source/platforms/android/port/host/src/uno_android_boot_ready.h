#pragma once
#include <atomic>
namespace uno::android_boot {
inline std::atomic_bool menu_seen{false};
inline void Reset() noexcept {menu_seen.store(false,std::memory_order_release);}
inline void ObserveVisibleHome(bool presented_home) noexcept {
 if(presented_home)menu_seen.store(true,std::memory_order_release);
}
inline bool Ready() noexcept {return menu_seen.load(std::memory_order_acquire);}
}
