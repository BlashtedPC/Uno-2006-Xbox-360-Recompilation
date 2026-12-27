#pragma once
#include <atomic>
#include <cstdint>
#include <limits>
namespace uno::discord {
class AndroidPresenceReady {
 public:
  void Publish(std::int64_t epoch,bool ready) noexcept {
    if(epoch<=0)return;
    const auto next=(static_cast<std::uint64_t>(epoch)<<1)|std::uint64_t(ready);
    auto current=state_.load(std::memory_order_acquire);
    // An older Activity may finish destruction after a newer one starts.
    while((current>>1)<=static_cast<std::uint64_t>(epoch)) {
      if(state_.compare_exchange_weak(current,next,std::memory_order_acq_rel,std::memory_order_acquire))return;
    }
  }
  bool Ready() const noexcept{return (state_.load(std::memory_order_acquire)&1u)!=0;}
 private:
  std::atomic<std::uint64_t> state_{0};
};
}
