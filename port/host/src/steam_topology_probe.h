#pragma once
#include <cstdint>
namespace recomp::steam_pad {
class TopologyProbe {
 public:
  template<class Scan> uint32_t Get(bool eligible,uint64_t now,uint64_t epoch,Scan&& scan){
    if(!eligible){Reset();return 0;}
    if(!valid_||epoch!=epoch_||now<last_||now-last_>=250000000ull){
      id_=scan();epoch_=epoch;last_=now;valid_=true;
    }
    return id_;
  }
  void Reset(){valid_=false;id_=0;}
 private:
  bool valid_=false;uint32_t id_=0;uint64_t last_=0,epoch_=0;
};
}
