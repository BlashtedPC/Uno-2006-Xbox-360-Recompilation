#pragma once
#include <atomic>
#include <cstdint>
namespace rexglue_guide::net {
// Writers hold the existing cosmetics mutex. Render threads only read Current.
// A newly eligible audience never accepts a frame prepared for old demand.
class AvatarDemandEpoch {
 public:
  uint64_t Current() const { return current_.load(std::memory_order_acquire); }
  bool Accept(uint64_t id) const { return id!=0 && Current()==id; }
  void SetWanted(bool wanted) {
    if(!wanted) {Reset();return;}
    if(!Current()) { if(++next_==0) ++next_; current_.store(next_,std::memory_order_release); }
  }
  void Reset(){current_.store(0,std::memory_order_release);}
 private:
  std::atomic<uint64_t> current_{0};
  uint64_t next_=0;
};
}
